/* A drawing object: its outline, hit test, handles, label box and JSON. */

#include "fd.h"

#include <string.h>

enum
{
	label_inset = 6 /* a label is inset from the outline by this many document units */
};

static ld_point point(int32_t x, int32_t y)
{
	ld_point p = {x, y};
	return p;
}

static int32_t abs_i32(int32_t v)
{
	return v < 0 ? -v : v;
}

fd_object fd_object_make(fd_shape kind, ld_rect position, fd_style style)
{
	fd_object o;
	memset(&o, 0, sizeof o);
	o.kind = kind;
	o.position = position;
	o.style = style;
	return o;
}

void fd_object_set_text(fd_object* o, dd_string text)
{
	const size_t n = fd_utf8_fit(text, FD_LABEL_CAPACITY);
	if (n != 0)
	{
		memmove(o->text, text.p, n);
	}
	o->text_len = (uint32_t)n;
}

bool fd_object_equal(const fd_object* a, const fd_object* b)
{
	return a->id == b->id && a->kind == b->kind && fd_rect_equal(a->position, b->position) &&
	       fd_style_equal(&a->style, &b->style) && a->text_len == b->text_len &&
	       memcmp(a->text, b->text, a->text_len) == 0;
}

int32_t fd_arrow_size(const fd_style* style)
{
	return 8 + style->line_width * 3;
}

void fd_object_build_path(const fd_object* o, fd_transform t, fd_path* out)
{
	if (fd_shape_linear(o->kind))
	{
		fd_build_line_path(fd_to_device(t, point(o->position.left, o->position.top)),
		                   fd_to_device(t, point(o->position.right, o->position.bottom)), out);
		return;
	}
	fd_build_shape_path(o->kind, fd_to_device_rect(t, o->position), out);
}

ld_rect fd_object_bounds(const fd_object* o)
{
	int32_t margin = o->style.line_width + 2;
	if (fd_shape_linear(o->kind) && (o->style.start_arrow || o->style.end_arrow))
	{
		margin += fd_arrow_size(&o->style);
	}
	return fd_rect_inflate(fd_rect_normalized(o->position), margin, margin);
}

bool fd_object_hit_test(const fd_object* o, ld_point doc_point, int32_t tolerance)
{
	const int32_t half = o->style.line_width / 2 + 2;
	const int32_t reach = tolerance > half ? tolerance : half;

	/* Building the outline is not free and the view hit tests on every move: reject the common miss first. */
	const ld_rect box = fd_rect_inflate(fd_object_bounds(o), reach, reach);
	if (doc_point.x < box.left || doc_point.x > box.right || doc_point.y < box.top || doc_point.y > box.bottom)
	{
		return false;
	}

	const fd_transform doc = {1.0f, 0.0f, 0.0f};
	fd_path path;
	fd_path_clear(&path);
	fd_object_build_path(o, doc, &path);
	if (fd_path_empty(&path))
	{
		return false;
	}
	const ld_pointf p = fd_to_device(doc, doc_point);
	return fd_path_contains(&path, p) || fd_path_near_edge(&path, p, (float)reach);
}

bool fd_object_within(const fd_object* o, ld_rect doc_rect)
{
	const ld_rect fixed = fd_rect_normalized(o->position);
	const ld_rect target = fd_rect_normalized(doc_rect);
	return fixed.left >= target.left && fixed.right <= target.right && fixed.top >= target.top &&
	       fixed.bottom <= target.bottom;
}

int32_t fd_object_handle_count(const fd_object* o)
{
	return fd_shape_linear(o->kind) ? 2 : 8;
}

ld_point fd_object_handle(const fd_object* o, int32_t index)
{
	const ld_rect r = o->position;
	if (fd_shape_linear(o->kind))
	{
		return index == 0 ? point(r.left, r.top) : point(r.right, r.bottom);
	}
	const int32_t mid_x = (r.left + r.right) / 2;
	const int32_t mid_y = (r.top + r.bottom) / 2;
	switch (index)
	{
	case 1: return point(mid_x, r.top);
	case 2: return point(r.right, r.top);
	case 3: return point(r.right, mid_y);
	case 4: return point(r.right, r.bottom);
	case 5: return point(mid_x, r.bottom);
	case 6: return point(r.left, r.bottom);
	case 7: return point(r.left, mid_y);
	default: return point(r.left, r.top);
	}
}

void fd_object_move_handle(fd_object* o, int32_t index, ld_point p)
{
	ld_rect* r = &o->position;
	if (fd_shape_linear(o->kind))
	{
		if (index == 0)
		{
			r->left = p.x;
			r->top = p.y;
		}
		else
		{
			r->right = p.x;
			r->bottom = p.y;
		}
		return;
	}
	switch (index)
	{
	case 0:
		r->left = p.x;
		r->top = p.y;
		break;
	case 1: r->top = p.y; break;
	case 2:
		r->right = p.x;
		r->top = p.y;
		break;
	case 3: r->right = p.x; break;
	case 4:
		r->right = p.x;
		r->bottom = p.y;
		break;
	case 5: r->bottom = p.y; break;
	case 6:
		r->left = p.x;
		r->bottom = p.y;
		break;
	case 7: r->left = p.x; break;
	default: break;
	}
}

void fd_object_offset(fd_object* o, int32_t dx, int32_t dy)
{
	o->position = fd_rect_offset(o->position, dx, dy);
}

ld_rect fd_label_rect(const fd_object* o, fd_transform t)
{
	ld_rect box = fd_rect_normalized(o->position);
	if (fd_shape_linear(o->kind))
	{
		/* Just above the middle of the line. */
		const int32_t cx = (box.left + box.right) / 2;
		const int32_t cy = (box.top + box.bottom) / 2;
		const int32_t half = (box.right - box.left) / 2 > 120 ? (box.right - box.left) / 2 : 120;
		const ld_rect above = {cx - half, cy + 58, cx + half, cy + 8};
		box = above;
	}
	else
	{
		box = fd_rect_inflate(box, -label_inset, -label_inset);
	}
	return fd_rectf_to_rect(
		fd_rectf_around(fd_to_device(t, point(box.left, box.top)), fd_to_device(t, point(box.right, box.bottom))));
}

ld_point fd_square_corner_target(ld_rect start, int32_t handle, ld_point target)
{
	/* Handles run clockwise from the top left, so a corner's opposite is four on. */
	ld_point anchor;
	switch (handle)
	{
	case 0: anchor = point(start.right, start.bottom); break;
	case 2: anchor = point(start.left, start.bottom); break;
	case 4: anchor = point(start.left, start.top); break;
	case 6: anchor = point(start.right, start.top); break;
	default: return target;
	}
	const int32_t dx = abs_i32(target.x - anchor.x);
	const int32_t dy = abs_i32(target.y - anchor.y);
	const int32_t size = dx > dy ? dx : dy;
	return point(anchor.x + (target.x < anchor.x ? -size : size), anchor.y + (target.y < anchor.y ? -size : size));
}

/* ---- JSON ----------------------------------------------------------------------------------------------------- */

static void rect_to_json(ld_rect r, fd_json_out* w)
{
	fd_json_object(w);
	fd_json_key(w, "left");
	fd_json_int(w, r.left);
	fd_json_key(w, "top");
	fd_json_int(w, r.top);
	fd_json_key(w, "right");
	fd_json_int(w, r.right);
	fd_json_key(w, "bottom");
	fd_json_int(w, r.bottom);
	fd_json_end_object(w);
}

static int32_t coordinate(const txt_json* doc, txt_json_node rect, const char* name)
{
	const int32_t v = fd_json_get_int(doc, rect, name, 0);
	return v < -FD_MAX_COORDINATE ? -FD_MAX_COORDINATE : (v > FD_MAX_COORDINATE ? FD_MAX_COORDINATE : v);
}

void fd_object_to_json(const fd_object* o, fd_json_out* w)
{
	fd_json_object(w);
	fd_json_key(w, "shape");
	fd_json_string(w, fd_shape_name(o->kind));
	fd_json_key(w, "position");
	rect_to_json(o->position, w);
	fd_json_key(w, "style");
	fd_style_to_json(&o->style, w);
	if (o->text_len != 0)
	{
		fd_json_key(w, "text");
		fd_json_string(w, fd_object_text(o));
	}
	fd_json_end_object(w);
}

fd_object fd_object_from_json(const txt_json* doc, txt_json_node node)
{
	const fd_style defaults = fd_style_default();
	const txt_json_node position = fd_json_member(doc, node, "position");
	const ld_rect r = {coordinate(doc, position, "left"), coordinate(doc, position, "top"),
	                   coordinate(doc, position, "right"), coordinate(doc, position, "bottom")};
	fd_object o = fd_object_make(fd_shape_from_name(fd_json_get_string(doc, node, "shape"), FD_SHAPE_RECTANGLE), r,
	                             fd_style_from_json(doc, fd_json_member(doc, node, "style"), &defaults));
	fd_object_set_text(&o, fd_json_get_string(doc, node, "text"));
	return o;
}

void fd_objects_to_json(const fd_object* objects, uint32_t count, fd_json_out* w)
{
	fd_json_array(w);
	for (uint32_t i = 0; i < count; ++i)
	{
		fd_object_to_json(&objects[i], w);
	}
	fd_json_end_array(w);
}

dd_status fd_objects_from_json(const txt_json* doc, txt_json_node node, const dd_allocator* alloc, fd_object** out,
                               uint32_t* count, dd_error* error)
{
	if (node == TXT_JSON_NONE || txt_json_kind_of(doc, node) != TXT_JSON_ARRAY)
	{
		return dd_fail(error, DD_MALFORMED, dd_string_cstr("expected an array of objects"));
	}
	const size_t n = txt_json_element_count(doc, node);
	if (n > UINT32_MAX / sizeof(fd_object))
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("too many objects"));
	}
	fd_object* objects = NULL;
	if (n != 0)
	{
		objects = (fd_object*)dd_alloc(alloc, n * sizeof(fd_object));
		if (objects == NULL)
		{
			return dd_fail(error, DD_NO_MEMORY, dd_string_cstr("out of memory"));
		}
	}
	for (size_t i = 0; i < n; ++i)
	{
		objects[i] = fd_object_from_json(doc, txt_json_element(doc, node, i));
	}
	*out = objects;
	*count = (uint32_t)n;
	return DD_OK;
}

void fd_objects_free(const dd_allocator* alloc, fd_object* objects, uint32_t count)
{
	if (objects != NULL)
	{
		dd_free(alloc, objects, count * sizeof(fd_object));
	}
}
