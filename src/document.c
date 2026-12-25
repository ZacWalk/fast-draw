/* A drawing: its objects back to front, its paper and page, its undo history, and its .fdr file. */

#include "fd.h"

#include "libdesktop/sys/file.h"
#include "libdesktop/sys/listing.h"
#include "libdesktop/sys/path.h"

#include <string.h>

static const char format_name[] = "fast-draw";

void fd_document_init(fd_document* d, const dd_allocator* alloc)
{
	memset(d, 0, sizeof *d);
	d->alloc = alloc;
	d->paper = 0xFFFFFFu;
	d->page.width = 1100; /* 11" x 8.5": landscape suits diagrams */
	d->page.height = 850;
	d->untitled = 1;
}

static void changed(fd_document* d)
{
	d->state = ++d->last_state;
}

static void snapshot_free(const dd_allocator* alloc, fd_snapshot* s)
{
	fd_objects_free(alloc, s->objects, s->count);
	s->objects = NULL;
	s->count = 0;
}

static void redo_clear(fd_document* d)
{
	for (uint32_t i = 0; i < d->redo_count; ++i)
	{
		snapshot_free(d->alloc, &d->redo[i]);
	}
	d->redo_count = 0;
}

static void history_clear(fd_document* d)
{
	for (uint32_t i = 0; i < d->undo_count; ++i)
	{
		snapshot_free(d->alloc, &d->undo[i]);
	}
	d->undo_count = 0;
	redo_clear(d);
	snapshot_free(d->alloc, &d->change_before);
	d->change_captured = false;
	d->change_depth = 0;
}

void fd_document_fini(fd_document* d)
{
	history_clear(d);
	if (d->objects != NULL)
	{
		dd_free(d->alloc, d->objects, d->capacity * sizeof(fd_object));
	}
	d->objects = NULL;
	d->count = 0;
	d->capacity = 0;
}

fd_document* fd_document_create(const dd_allocator* alloc)
{
	fd_document* d = (fd_document*)dd_alloc(alloc, sizeof(fd_document));
	if (d != NULL)
	{
		fd_document_init(d, alloc);
	}
	return d;
}

void fd_document_destroy(fd_document* d)
{
	if (d != NULL)
	{
		const dd_allocator* alloc = d->alloc;
		fd_document_fini(d);
		dd_free(alloc, d, sizeof(fd_document));
	}
}

void fd_document_title(const fd_document* d, ld_string_buf* out)
{
	if (d->path_len != 0)
	{
		ld_string_buf_add(out, sys_path_file_name(fd_document_path(d)));
		return;
	}
	ld_string_buf_add(out, (dd_string)DD_STR("Untitled "));
	ld_string_buf_add_u64(out, (uint64_t)d->untitled);
}

static bool reserve(fd_document* d, uint32_t count)
{
	if (count <= d->capacity)
	{
		return true;
	}
	uint32_t capacity = d->capacity < 16 ? 16 : d->capacity;
	while (capacity < count)
	{
		capacity *= 2;
	}
	fd_object* objects = (fd_object*)dd_alloc(d->alloc, capacity * sizeof(fd_object));
	if (objects == NULL)
	{
		return false;
	}
	if (d->count != 0)
	{
		memcpy(objects, d->objects, d->count * sizeof(fd_object));
	}
	if (d->objects != NULL)
	{
		dd_free(d->alloc, d->objects, d->capacity * sizeof(fd_object));
	}
	d->objects = objects;
	d->capacity = capacity;
	return true;
}

fd_document* fd_document_clone(const fd_document* d)
{
	fd_document* copy = fd_document_create(d->alloc);
	if (copy == NULL)
	{
		return NULL;
	}
	if (!reserve(copy, d->count))
	{
		fd_document_destroy(copy);
		return NULL;
	}
	if (d->count != 0)
	{
		memcpy(copy->objects, d->objects, d->count * sizeof(fd_object));
	}
	copy->count = d->count;
	copy->paper = d->paper;
	copy->page = d->page;
	copy->next_id = d->next_id;
	copy->untitled = d->untitled;
	copy->state = d->state;
	copy->last_state = d->last_state;
	copy->saved_state = d->saved_state;
	copy->path_len = d->path_len;
	memcpy(copy->path, d->path, d->path_len);
	return copy;
}

uint64_t fd_document_add(fd_document* d, const fd_object* o)
{
	if (!reserve(d, d->count + 1))
	{
		return 0;
	}
	fd_object* added = &d->objects[d->count++];
	*added = *o;
	added->id = ++d->next_id;
	changed(d);
	return added->id;
}

bool fd_document_add_all(fd_document* d, const fd_object* objects, uint32_t count, uint64_t* first)
{
	/* The room for all of them is taken first, so no add in the change can be refused. */
	if (count > UINT32_MAX - d->count || !reserve(d, d->count + count))
	{
		return false;
	}
	*first = d->next_id + 1;
	fd_document_begin_change(d);
	for (uint32_t i = 0; i < count; ++i)
	{
		(void)fd_document_add(d, &objects[i]);
	}
	fd_document_commit_change(d);
	return true;
}

int32_t fd_document_index(const fd_document* d, uint64_t id)
{
	if (id == 0)
	{
		return -1;
	}
	for (uint32_t i = 0; i < d->count; ++i)
	{
		if (d->objects[i].id == id)
		{
			return (int32_t)i;
		}
	}
	return -1;
}

fd_object* fd_document_find(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	return i < 0 ? NULL : &d->objects[i];
}

bool fd_document_contains(const fd_document* d, uint64_t id)
{
	return fd_document_index(d, id) >= 0;
}

void fd_document_remove(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	if (i < 0)
	{
		return;
	}
	const uint32_t at = (uint32_t)i;
	memmove(&d->objects[at], &d->objects[at + 1], (d->count - at - 1) * sizeof(fd_object));
	d->count--;
	changed(d);
}

uint64_t fd_document_object_at(const fd_document* d, ld_point doc_point, int32_t tolerance)
{
	/* Top down, so the frontmost object wins. */
	for (uint32_t i = d->count; i-- > 0;)
	{
		if (fd_object_hit_test(&d->objects[i], doc_point, tolerance))
		{
			return d->objects[i].id;
		}
	}
	return 0;
}

void fd_document_move_to_front(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	if (i < 0 || (uint32_t)i + 1 == d->count)
	{
		return;
	}
	const uint32_t at = (uint32_t)i;
	const fd_object moved = d->objects[at];
	memmove(&d->objects[at], &d->objects[at + 1], (d->count - at - 1) * sizeof(fd_object));
	d->objects[d->count - 1] = moved;
	changed(d);
}

void fd_document_move_to_back(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	if (i <= 0)
	{
		return;
	}
	const uint32_t at = (uint32_t)i;
	const fd_object moved = d->objects[at];
	memmove(&d->objects[1], &d->objects[0], at * sizeof(fd_object));
	d->objects[0] = moved;
	changed(d);
}

static void swap_objects(fd_document* d, uint32_t a, uint32_t b)
{
	const fd_object t = d->objects[a];
	d->objects[a] = d->objects[b];
	d->objects[b] = t;
	changed(d);
}

void fd_document_move_forward(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	if (i < 0 || (uint32_t)i + 1 == d->count)
	{
		return;
	}
	swap_objects(d, (uint32_t)i, (uint32_t)i + 1);
}

void fd_document_move_backward(fd_document* d, uint64_t id)
{
	const int32_t i = fd_document_index(d, id);
	if (i <= 0)
	{
		return;
	}
	swap_objects(d, (uint32_t)i, (uint32_t)i - 1);
}

void fd_document_set_paper(fd_document* d, fd_colour colour)
{
	d->paper = colour;
	changed(d);
}

void fd_document_set_page(fd_document* d, ld_size size)
{
	if (size.width <= 0 || size.height <= 0 || (size.width == d->page.width && size.height == d->page.height))
	{
		return;
	}
	d->page = size;
	changed(d);
}

/* ---- History -------------------------------------------------------------------------------------------------- */

static bool capture(const fd_document* d, fd_snapshot* out)
{
	out->paper = d->paper;
	out->page = d->page;
	out->count = d->count;
	out->state = d->state;
	out->objects = NULL;
	if (d->count == 0)
	{
		return true;
	}
	out->objects = (fd_object*)dd_alloc(d->alloc, d->count * sizeof(fd_object));
	if (out->objects == NULL)
	{
		return false;
	}
	memcpy(out->objects, d->objects, d->count * sizeof(fd_object));
	return true;
}

static bool snapshot_matches(const fd_document* d, const fd_snapshot* s)
{
	if (s->paper != d->paper || s->page.width != d->page.width || s->page.height != d->page.height ||
	    s->count != d->count)
	{
		return false;
	}
	for (uint32_t i = 0; i < s->count; ++i)
	{
		if (!fd_object_equal(&s->objects[i], &d->objects[i]))
		{
			return false;
		}
	}
	return true;
}

/* Swaps a snapshot in: the document's own objects go to out. */
static void restore(fd_document* d, fd_snapshot* s, fd_snapshot* out)
{
	out->objects = d->objects;
	out->count = d->count;
	out->paper = d->paper;
	out->page = d->page;
	out->state = d->state;
	d->objects = s->objects;
	d->count = s->count;
	d->capacity = s->count;
	d->paper = s->paper;
	d->page = s->page;
	d->state = s->state;
	s->objects = NULL;
	s->count = 0;
}

static void push(fd_snapshot* stack, uint32_t* count, const dd_allocator* alloc, fd_snapshot s)
{
	if (*count == FD_HISTORY)
	{
		snapshot_free(alloc, &stack[0]);
		memmove(&stack[0], &stack[1], (FD_HISTORY - 1) * sizeof(fd_snapshot));
		(*count)--;
	}
	stack[(*count)++] = s;
}

void fd_document_begin_change(fd_document* d)
{
	if (d->change_depth++ > 0)
	{
		return;
	}
	d->change_state = d->state;
	d->change_captured = capture(d, &d->change_before);
}

void fd_document_commit_change(fd_document* d)
{
	if (d->change_depth == 0 || --d->change_depth > 0)
	{
		return;
	}
	if (!d->change_captured)
	{
		/* No snapshot exists to compare against or put in Undo. Never mistake an older entry for this edit. */
		changed(d);
		redo_clear(d);
		return;
	}
	/* Dragging, restyling and labelling change objects in place, so only here can it be told whether anything
	   really happened. */
	if (snapshot_matches(d, &d->change_before))
	{
		snapshot_free(d->alloc, &d->change_before);
		d->state = d->change_state;
	}
	else
	{
		push(d->undo, &d->undo_count, d->alloc, d->change_before);
		d->change_before = (fd_snapshot){0};
		redo_clear(d);
		changed(d);
	}
	d->change_captured = false;
}

void fd_document_cancel_change(fd_document* d)
{
	d->change_depth = 0;
	if (d->change_captured)
	{
		const uint32_t capacity = d->capacity;
		fd_snapshot current;
		restore(d, &d->change_before, &current);
		if (current.objects != NULL)
		{
			dd_free(d->alloc, current.objects, capacity * sizeof(fd_object));
		}
		d->change_captured = false;
	}
	else
	{
		/* With nothing to restore, what was done stays done: as in a commit, it is an edit. */
		changed(d);
	}
}

void fd_document_abandon_change(fd_document* d)
{
	snapshot_free(d->alloc, &d->change_before);
	d->change_depth = 0;
	d->change_captured = false;
}

/* Shrinks the document's array to its count, as a snapshot's size is always its count; false, changing nothing, when
   the exact array is refused. */
static bool shrink_to_count(fd_document* d)
{
	if (d->capacity == d->count)
	{
		return true;
	}
	fd_object* exact = NULL;
	if (d->count != 0)
	{
		exact = (fd_object*)dd_alloc(d->alloc, d->count * sizeof(fd_object));
		if (exact == NULL)
		{
			return false;
		}
		memcpy(exact, d->objects, d->count * sizeof(fd_object));
	}
	if (d->objects != NULL)
	{
		dd_free(d->alloc, d->objects, d->capacity * sizeof(fd_object));
	}
	d->objects = exact;
	d->capacity = d->count;
	return true;
}

static bool step(fd_document* d, fd_snapshot* from, uint32_t* from_count, fd_snapshot* to, uint32_t* to_count)
{
	if (d->change_depth > 0 || *from_count == 0 || !shrink_to_count(d))
	{
		return false;
	}
	fd_snapshot current;
	restore(d, &from[*from_count - 1], &current);
	(*from_count)--;
	push(to, to_count, d->alloc, current);
	return true;
}

bool fd_document_undo(fd_document* d)
{
	/* A drag in progress owns the document: replacing the objects under it would leave the view working from a
	   half-applied edit. */
	return step(d, d->undo, &d->undo_count, d->redo, &d->redo_count);
}

bool fd_document_redo(fd_document* d)
{
	return step(d, d->redo, &d->redo_count, d->undo, &d->undo_count);
}

/* ---- Files ---------------------------------------------------------------------------------------------------- */

/* What the handle is, refused unless a file a drawing could be read from. */
static dd_status check_readable(const sys_file_info* info, dd_error* error)
{
	if (info->kind == SYS_KIND_DIRECTORY)
	{
		return dd_fail(error, DD_IS_DIRECTORY, dd_string_cstr("it is a folder, not a file"));
	}
	if (info->kind != SYS_KIND_FILE)
	{
		return dd_fail(error, DD_UNSUPPORTED, dd_string_cstr("it is not a file"));
	}
	if (info->size > FD_MAX_FILE)
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("it is larger than a drawing can be"));
	}
	return DD_OK;
}

dd_status fd_read_file(dd_string path, const dd_allocator* alloc, uint8_t** out, size_t* size, dd_error* error)
{
	*out = NULL;
	*size = 0;
	/* The path is looked at before it is opened: a device or a pipe is refused by its name, since opening one may wait
	   for a writer. A link is resolved first and what it reaches looked at the same way, so a link to a pipe is refused
	   before the open too; the handle is checked again after it. */
	sys_file_info info;
	dd_status status = sys_path_info(path, &info, error);
	if (status != DD_OK)
	{
		return status;
	}
	uint8_t resolved_text[FD_PATH_TEXT * 2];
	if (info.kind == SYS_KIND_LINK)
	{
		dd_string resolved = {NULL, 0};
		status = sys_path_canonical(path, dd_slice_u8_make(resolved_text, sizeof resolved_text), &resolved, error);
		if (status == DD_OK)
		{
			status = sys_path_info(resolved, &info, error);
		}
		if (status != DD_OK)
		{
			return status;
		}
		path = resolved;
	}
	status = check_readable(&info, error);
	if (status != DD_OK)
	{
		return status;
	}
	const sys_open_mode mode = {.access = SYS_ACCESS_READ,
	                            .disposition = SYS_OPEN_EXISTING,
	                            .share = SYS_SHARE_ALL,
	                            .sequential = true};
	sys_file file;
	status = sys_file_open(path, mode, &file, error);
	if (status != DD_OK)
	{
		return status;
	}
	status = sys_file_get_info(&file, &info, error);
	if (status == DD_OK)
	{
		status = check_readable(&info, error);
	}
	const size_t length = status == DD_OK ? (size_t)info.size : 0;
	uint8_t* bytes = NULL;
	if (length != 0)
	{
		bytes = (uint8_t*)dd_alloc(alloc, length);
		if (bytes == NULL)
		{
			status = dd_fail(error, DD_NO_MEMORY, dd_string_cstr("there is not the memory to read it"));
		}
	}
	if (bytes != NULL)
	{
		size_t done = 0;
		status = sys_file_read_at(&file, 0, dd_slice_u8_make(bytes, length), &done, error);
		if (status == DD_OK && done != length)
		{
			status = dd_fail(error, DD_CHANGED, dd_string_cstr("it changed while it was read"));
		}
	}
	sys_file_close(&file);
	if (status != DD_OK)
	{
		if (bytes != NULL)
		{
			dd_free(alloc, bytes, length);
		}
		return status;
	}
	*out = bytes;
	*size = length;
	return DD_OK;
}

dd_status fd_write_file_atomic(dd_string path, dd_view_u8 data, dd_error* error)
{
	uint8_t storage[FD_PATH_TEXT + 64];
	dd_slice_u8 room = {storage, sizeof storage};
	dd_string temp = {NULL, 0};
	sys_file file;
	dd_status status = sys_temp_file_beside(path, dd_string_cstr(".tmp"), room, &temp, &file, error);
	if (status != DD_OK)
	{
		return status;
	}
	size_t done = 0;
	status = data.len == 0 ? DD_OK : sys_file_write_at(&file, 0, data, &done, error);
	if (status == DD_OK && done != data.len)
	{
		status = dd_fail(error, DD_IO, dd_string_cstr("cannot save the file: the disk took only part of it"));
	}
	if (status == DD_OK)
	{
		status = sys_file_flush(&file, error);
	}
	sys_file_close(&file);
	if (status == DD_OK)
	{
		status = sys_path_replace(temp, path, error);
	}
	if (status != DD_OK)
	{
		dd_error ignored;
		(void)sys_path_delete(temp, &ignored);
	}
	return status;
}

static bool string_is(dd_string s, const char* text)
{
	const dd_string t = dd_string_cstr(text);
	return s.len == t.len && memcmp(s.p, t.p, t.len) == 0;
}

static dd_status read_document(fd_document* d, const txt_json* json, dd_error* error)
{
	const txt_json_node root = txt_json_root(json);
	if (!string_is(fd_json_get_string(json, root, "format"), format_name))
	{
		return dd_fail(error, DD_MALFORMED, dd_string_cstr("this is not a fast-draw document"));
	}
	if (fd_json_get_int(json, root, "version", 0) > FD_FORMAT_VERSION)
	{
		return dd_fail(error, DD_UNSUPPORTED, dd_string_cstr("the document was written by a newer version"));
	}
	const fd_colour paper = fd_colour_from_hex(fd_json_get_string(json, root, "paperColour"), d->paper);
	const txt_json_node page = fd_json_member(json, root, "page");
	ld_size size = {fd_json_get_int(json, page, "width", d->page.width),
	                fd_json_get_int(json, page, "height", d->page.height)};
	fd_object* objects = NULL;
	uint32_t count = 0;
	const dd_status status = fd_objects_from_json(json, fd_json_member(json, root, "objects"), d->alloc, &objects,
	                                              &count, error);
	if (status != DD_OK)
	{
		return status;
	}
	d->paper = paper;
	if (size.width > 0 && size.height > 0)
	{
		d->page.width = size.width < FD_MAX_PAGE ? size.width : FD_MAX_PAGE;
		d->page.height = size.height < FD_MAX_PAGE ? size.height : FD_MAX_PAGE;
	}
	if (d->objects != NULL)
	{
		dd_free(d->alloc, d->objects, d->capacity * sizeof(fd_object));
	}
	d->objects = objects;
	d->count = count;
	d->capacity = count;
	for (uint32_t i = 0; i < count; ++i)
	{
		d->objects[i].id = ++d->next_id;
	}
	return DD_OK;
}

dd_status fd_document_load(fd_document* d, dd_string path, dd_error* error)
{
	if (path.len > FD_PATH_TEXT)
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("the path is too long"));
	}
	uint8_t* bytes = NULL;
	size_t size = 0;
	dd_status status = fd_read_file(path, d->alloc, &bytes, &size, error);
	if (status != DD_OK)
	{
		return status;
	}
	fd_json_doc json = {NULL, NULL};
	status = fd_json_parse(dd_string_make(bytes, size), d->alloc, &json, error);
	if (bytes != NULL)
	{
		dd_free(d->alloc, bytes, size);
	}
	if (status != DD_OK)
	{
		return status;
	}
	status = read_document(d, json.doc, error);
	fd_json_free(&json);
	if (status != DD_OK)
	{
		return status;
	}
	history_clear(d);
	memmove(d->path, path.p, path.len);
	d->path_len = (uint32_t)path.len;
	changed(d);
	d->saved_state = d->state;
	return DD_OK;
}

void fd_document_write(const fd_document* d, fd_text* out)
{
	char hex[8];
	fd_json_out w;
	fd_json_out_init(&w, out);
	fd_json_object(&w);
	fd_json_key(&w, "format");
	fd_json_string(&w, dd_string_cstr(format_name));
	fd_json_key(&w, "version");
	fd_json_int(&w, FD_FORMAT_VERSION);
	fd_json_key(&w, "units");
	fd_json_string(&w, dd_string_cstr("0.01in, origin at page centre, y up"));
	fd_json_key(&w, "page");
	fd_json_object(&w);
	fd_json_key(&w, "width");
	fd_json_int(&w, d->page.width);
	fd_json_key(&w, "height");
	fd_json_int(&w, d->page.height);
	fd_json_end_object(&w);
	fd_json_key(&w, "paperColour");
	fd_colour_to_hex(d->paper, hex);
	fd_json_string(&w, dd_string_cstr(hex));
	fd_json_key(&w, "objects");
	fd_objects_to_json(d->objects, d->count, &w);
	fd_json_end_object(&w);
}

dd_status fd_document_save(fd_document* d, dd_string path, dd_error* error)
{
	if (path.len > FD_PATH_TEXT)
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("the path is too long"));
	}
	fd_text text;
	fd_text_init(&text, d->alloc);
	fd_document_write(d, &text);
	if (text.failed)
	{
		fd_text_free(&text);
		return dd_fail(error, DD_NO_MEMORY, dd_string_cstr("out of memory"));
	}
	dd_view_u8 bytes = {text.p, text.len};
	const dd_status status = fd_write_file_atomic(path, bytes, error);
	fd_text_free(&text);
	if (status != DD_OK)
	{
		return status;
	}
	fd_document_saved_to(d, path, d->state);
	return DD_OK;
}

void fd_document_saved_to(fd_document* d, dd_string path, uint64_t state)
{
	if (path.len != 0 && path.len <= FD_PATH_TEXT)
	{
		if (path.p != d->path)
		{
			memmove(d->path, path.p, path.len);
		}
		d->path_len = (uint32_t)path.len;
	}
	d->saved_state = state;
}
