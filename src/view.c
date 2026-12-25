/* The interaction model a canvas drives: one drawing's selection, tools, drags, label editing, zoom and scroll, and
   its painting through draw's recorder. Device coordinates are the canvas's pixels. */

#include "fd.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static const float min_zoom = 0.1f;
static const float max_zoom = 8.0f;
static const float zoom_step = 1.25f;

/* Letter landscape and portrait, A4 landscape and portrait, A3 landscape. */
static const ld_size page_sizes[FD_PAGE_SIZES] = {{1100, 850}, {850, 1100}, {1169, 827}, {827, 1169}, {1654, 1169}};

ld_size fd_page_size(int32_t index)
{
	if (index < 0 || index >= FD_PAGE_SIZES)
	{
		return page_sizes[0];
	}
	return page_sizes[index];
}

static int32_t scale_px(const fd_view* v, int32_t value)
{
	return (int32_t)lround((double)value * v->dpi_scale);
}

static float scale_pxf(const fd_view* v, float value)
{
	return value * (float)v->dpi_scale;
}

static int32_t clamp_i32(int32_t value, int32_t low, int32_t high)
{
	return value < low ? low : (value > high ? high : value);
}

static ld_rect centred_rect(ld_point centre, int32_t width, int32_t height)
{
	const ld_rect r = {centre.x - width / 2, centre.y + height / 2, centre.x + width / 2, centre.y - height / 2};
	return r;
}

static int32_t round_to(int32_t value, int32_t step)
{
	const int32_t half = value >= 0 ? step / 2 : -step / 2;
	return (value + half) / step * step;
}

static void invalidate(fd_view* v)
{
	v->dirty = true;
}

static void changed(fd_view* v)
{
	v->changed = true;
}

/* ---- Creation and layout -------------------------------------------------------------------------------------- */

static void update_scroll(fd_view* v);

fd_view* fd_view_create(const dd_allocator* alloc, fd_document* doc)
{
	fd_view* v = (fd_view*)dd_alloc(alloc, sizeof(fd_view));
	if (v == NULL)
	{
		fd_document_destroy(doc);
		return NULL;
	}
	memset(v, 0, sizeof *v);
	v->alloc = alloc;
	v->doc = doc != NULL ? doc : fd_document_create(alloc);
	if (v->doc == NULL)
	{
		dd_free(alloc, v, sizeof(fd_view));
		return NULL;
	}
	v->style = fd_style_default();
	v->tool.kind = FD_TOOL_SELECT;
	v->tool.shape = FD_SHAPE_RECTANGLE;
	v->zoom = 1.0f;
	v->dpi_scale = 1.0;
	v->show_grid = true;
	v->snap = true;
	v->drag = FD_DRAG_NONE;
	v->caret_visible = true;
	v->cursor = FD_CURSOR_ARROW;
	update_scroll(v);
	return v;
}

void fd_view_destroy(fd_view* v)
{
	if (v == NULL)
	{
		return;
	}
	if (v->selection != NULL)
	{
		dd_free(v->alloc, v->selection, v->selection_capacity * sizeof(uint64_t));
	}
	if (v->drag_selection != NULL)
	{
		dd_free(v->alloc, v->drag_selection, v->drag_selection_capacity * sizeof(uint64_t));
	}
	fd_document_destroy(v->doc);
	dd_free(v->alloc, v, sizeof(fd_view));
}

void fd_view_set_viewport(fd_view* v, ld_size pixels, double dpi_scale)
{
	v->viewport = pixels;
	v->dpi_scale = dpi_scale > 0.0 ? dpi_scale : 1.0;
	update_scroll(v);
}

/* ---- Coordinates ---------------------------------------------------------------------------------------------- */

fd_transform fd_view_transform(const fd_view* v)
{
	const ld_size page = v->doc->page;
	const float margin = scale_pxf(v, (float)FD_PAGE_MARGIN);
	fd_transform t;
	t.scale = (float)(v->dpi_scale * 96.0 / 100.0) * v->zoom;
	t.offset_x = margin - (float)v->scroll.x + (float)page.width * 0.5f * t.scale;
	t.offset_y = margin - (float)v->scroll.y + (float)page.height * 0.5f * t.scale;
	return t;
}

ld_point fd_view_to_doc(const fd_view* v, ld_point device)
{
	const ld_pointf p = {(float)device.x, (float)device.y};
	return fd_to_doc(fd_view_transform(v), p);
}

int32_t fd_view_hit_tolerance(const fd_view* v)
{
	const int32_t reach = (int32_t)(scale_pxf(v, 5.0f) / fd_view_transform(v).scale);
	return reach > 3 ? reach : 3;
}

static ld_point snap_point(const fd_view* v, ld_point doc_point, bool alt)
{
	if (!v->snap || alt)
	{
		return doc_point;
	}
	const ld_point p = {round_to(doc_point.x, FD_MINOR_GRID), round_to(doc_point.y, FD_MINOR_GRID)};
	return p;
}

ld_point fd_view_snap(const fd_view* v, ld_point doc_point)
{
	return snap_point(v, doc_point, v->alt_held);
}

int32_t fd_view_handle_at(const fd_view* v, const fd_object* o, ld_point doc_point)
{
	const int32_t reach = (int32_t)(scale_pxf(v, 6.0f) / fd_view_transform(v).scale);
	const int32_t count = fd_object_handle_count(o);
	for (int32_t i = 0; i < count; ++i)
	{
		const ld_point handle = fd_object_handle(o, i);
		if (abs(handle.x - doc_point.x) <= reach && abs(handle.y - doc_point.y) <= reach)
		{
			return i;
		}
	}
	return -1;
}

/* ---- Selection ------------------------------------------------------------------------------------------------ */

static fd_object* find(const fd_view* v, uint64_t id)
{
	return id == 0 ? NULL : fd_document_find(v->doc, id);
}

fd_object* fd_view_primary(const fd_view* v)
{
	return v->selection_count == 0 ? NULL : find(v, v->selection[0]);
}

bool fd_view_is_selected(const fd_view* v, uint64_t id)
{
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		if (v->selection[i] == id)
		{
			return true;
		}
	}
	return false;
}

static bool reserve_selection(fd_view* v, uint32_t count)
{
	if (count <= v->selection_capacity)
	{
		return true;
	}
	uint32_t capacity = v->selection_capacity < 16 ? 16 : v->selection_capacity;
	while (capacity < count)
	{
		capacity *= 2;
	}
	uint64_t* ids = (uint64_t*)dd_alloc(v->alloc, capacity * sizeof(uint64_t));
	if (ids == NULL)
	{
		return false;
	}
	if (v->selection_count != 0)
	{
		memcpy(ids, v->selection, v->selection_count * sizeof(uint64_t));
	}
	if (v->selection != NULL)
	{
		dd_free(v->alloc, v->selection, v->selection_capacity * sizeof(uint64_t));
	}
	v->selection = ids;
	v->selection_capacity = capacity;
	return true;
}

/* Appends without the check for a duplicate: for ids just made. */
static void push_selection(fd_view* v, uint64_t id)
{
	if (id != 0 && reserve_selection(v, v->selection_count + 1))
	{
		v->selection[v->selection_count++] = id;
	}
}

static void add_to_selection(fd_view* v, uint64_t id)
{
	if (id != 0 && !fd_view_is_selected(v, id))
	{
		push_selection(v, id);
	}
}

static void remove_from_selection(fd_view* v, uint64_t id)
{
	uint32_t kept = 0;
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		if (v->selection[i] != id)
		{
			v->selection[kept++] = v->selection[i];
		}
	}
	v->selection_count = kept;
}

static void keep_existing_selection(fd_view* v)
{
	uint32_t kept = 0;
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		if (fd_document_contains(v->doc, v->selection[i]))
		{
			v->selection[kept++] = v->selection[i];
		}
	}
	v->selection_count = kept;
}

/* Keeps the selection for a Ctrl-drag to give back if it is cancelled: the copies it drags are undone with it. */
static bool keep_drag_selection(fd_view* v)
{
	if (v->selection_count > v->drag_selection_capacity)
	{
		uint64_t* ids = (uint64_t*)dd_alloc(v->alloc, v->selection_capacity * sizeof(uint64_t));
		if (ids == NULL)
		{
			return false;
		}
		if (v->drag_selection != NULL)
		{
			dd_free(v->alloc, v->drag_selection, v->drag_selection_capacity * sizeof(uint64_t));
		}
		v->drag_selection = ids;
		v->drag_selection_capacity = v->selection_capacity;
	}
	memcpy(v->drag_selection, v->selection, v->selection_count * sizeof(uint64_t));
	v->drag_selection_count = v->selection_count;
	return true;
}

static void restore_drag_selection(fd_view* v)
{
	if (v->drag_selection_count != 0 && reserve_selection(v, v->drag_selection_count))
	{
		memcpy(v->selection, v->drag_selection, v->drag_selection_count * sizeof(uint64_t));
		v->selection_count = v->drag_selection_count;
	}
	v->drag_selection_count = 0;
}

void fd_view_select(fd_view* v, uint64_t id, bool add)
{
	if (!add)
	{
		v->selection_count = 0;
	}
	add_to_selection(v, id);
	invalidate(v);
	changed(v);
}

void fd_view_select_all(fd_view* v)
{
	v->selection_count = 0;
	for (uint32_t i = 0; i < v->doc->count; ++i)
	{
		push_selection(v, v->doc->objects[i].id);
	}
	invalidate(v);
	changed(v);
}

void fd_view_clear_selection(fd_view* v)
{
	if (v->selection_count == 0)
	{
		return;
	}
	fd_view_select(v, 0, false);
}

void fd_view_delete_selection(fd_view* v)
{
	if (v->selection_count == 0)
	{
		return;
	}
	fd_view_end_editing(v);
	fd_document_begin_change(v->doc);
	const uint32_t count = v->selection_count;
	v->selection_count = 0;
	for (uint32_t i = 0; i < count; ++i)
	{
		fd_document_remove(v->doc, v->selection[i]);
	}
	fd_document_commit_change(v->doc);
	invalidate(v);
	changed(v);
}

void fd_view_drop_missing_selection(fd_view* v)
{
	keep_existing_selection(v);
	invalidate(v);
	changed(v);
}

void fd_view_duplicate_selection(fd_view* v)
{
	if (v->selection_count == 0)
	{
		return;
	}
	const size_t bytes = v->selection_count * sizeof(fd_object);
	fd_object* copies = (fd_object*)dd_alloc(v->alloc, bytes);
	if (copies == NULL)
	{
		return;
	}
	uint32_t count = 0;
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		const fd_object* source = find(v, v->selection[i]);
		if (source != NULL)
		{
			copies[count] = *source;
			fd_object_offset(&copies[count], FD_MINOR_GRID, -FD_MINOR_GRID);
			++count;
		}
	}
	uint64_t first = 0;
	if (fd_document_add_all(v->doc, copies, count, &first))
	{
		/* The copies replace the originals in the selection. */
		for (uint32_t i = 0; i < count; ++i)
		{
			v->selection[i] = first + i;
		}
		v->selection_count = count;
		invalidate(v);
		changed(v);
	}
	dd_free(v->alloc, copies, bytes);
}

void fd_view_nudge_selection(fd_view* v, int32_t dx, int32_t dy)
{
	if (v->selection_count == 0)
	{
		return;
	}
	fd_document_begin_change(v->doc);
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		fd_object* o = find(v, v->selection[i]);
		if (o != NULL)
		{
			fd_object_offset(o, dx, dy);
		}
	}
	fd_document_commit_change(v->doc);
	invalidate(v);
	changed(v);
}

void fd_view_align_selection(fd_view* v, fd_command command)
{
	if (v->selection_count < 2)
	{
		return;
	}
	bool any = false;
	ld_rect group = {0, 0, 0, 0}; /* left min x, right max x, top min y, bottom max y */
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		const fd_object* o = find(v, v->selection[i]);
		if (o == NULL)
		{
			continue;
		}
		const ld_rect each = fd_rect_normalized(o->position);
		if (!any)
		{
			group = each;
			any = true;
			continue;
		}
		group.left = each.left < group.left ? each.left : group.left;
		group.right = each.right > group.right ? each.right : group.right;
		group.top = each.top < group.top ? each.top : group.top;
		group.bottom = each.bottom > group.bottom ? each.bottom : group.bottom;
	}
	if (!any)
	{
		return;
	}
	fd_document_begin_change(v->doc);
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		fd_object* o = find(v, v->selection[i]);
		if (o == NULL)
		{
			continue;
		}
		/* Normalized, top is the lower y and bottom the higher: document y points up. */
		const ld_rect each = fd_rect_normalized(o->position);
		int32_t dx = 0;
		int32_t dy = 0;
		if (command == FD_CMD_ALIGN_LEFT)
		{
			dx = group.left - each.left;
		}
		else if (command == FD_CMD_ALIGN_RIGHT)
		{
			dx = group.right - each.right;
		}
		else if (command == FD_CMD_ALIGN_CENTRE)
		{
			dx = (group.left + group.right) / 2 - (each.left + each.right) / 2;
		}
		else if (command == FD_CMD_ALIGN_TOP)
		{
			dy = group.bottom - each.bottom;
		}
		else if (command == FD_CMD_ALIGN_BOTTOM)
		{
			dy = group.top - each.top;
		}
		else if (command == FD_CMD_ALIGN_MIDDLE)
		{
			dy = (group.top + group.bottom) / 2 - (each.top + each.bottom) / 2;
		}
		fd_object_offset(o, dx, dy);
	}
	fd_document_commit_change(v->doc);
	invalidate(v);
	changed(v);
}

fd_style fd_view_effective_style(const fd_view* v)
{
	const fd_object* o = fd_view_primary(v);
	return o != NULL ? o->style : v->style;
}

void fd_view_apply_style(fd_view* v, const fd_style* style)
{
	/* Only the fields the sidebar changed are pushed onto the selection, so a mixed selection keeps the rest of its
	   own styling. The defaults for new objects take the same change and nothing else: the panel is showing a
	   selected object's style, and copying all of it would hand, say, a text label's missing fill and outline to the
	   next shape. */
	const fd_style previous = fd_view_effective_style(v);
	fd_style_apply_delta(&previous, style, &v->style);
	if (v->selection_count != 0)
	{
		fd_document_begin_change(v->doc);
		for (uint32_t i = 0; i < v->selection_count; ++i)
		{
			fd_object* o = find(v, v->selection[i]);
			if (o != NULL)
			{
				fd_style_apply_delta(&previous, style, &o->style);
			}
		}
		fd_document_commit_change(v->doc);
	}
	invalidate(v);
	changed(v);
}

void fd_view_set_tool(fd_view* v, fd_tool tool)
{
	if (v->tool.kind == tool.kind && v->tool.shape == tool.shape)
	{
		return;
	}
	v->tool = tool;
	if (tool.kind != FD_TOOL_SELECT)
	{
		fd_view_end_editing(v);
	}
	changed(v);
}

void fd_view_set_label(fd_view* v, dd_string text)
{
	fd_object* o = fd_view_primary(v);
	if (o == NULL)
	{
		return;
	}
	fd_view_end_editing(v);
	fd_document_begin_change(v->doc);
	o = fd_view_primary(v);
	fd_object_set_text(o, text);
	fd_document_commit_change(v->doc);
	invalidate(v);
	changed(v);
}

/* ---- Painting ------------------------------------------------------------------------------------------------- */

static draw_color rgb(uint32_t r, uint32_t g, uint32_t b, uint32_t a)
{
	return draw_color_rgba8(r, g, b, a);
}

static ld_rect offset_rect(ld_rect r, ld_rect pixels)
{
	return fd_rect_offset(r, pixels.left, pixels.top);
}

static void paint_page(const fd_view* v, draw_recorder* rec, fd_transform t)
{
	const ld_size page = v->doc->page;
	const ld_rect doc_page = {-page.width / 2, page.height / 2, page.width / 2, -page.height / 2};
	const fd_rectf device = fd_to_device_rect(t, doc_page);
	/* The page sits on whole pixels, so it, its shadow and its grid are rectangles. */
	const ld_rect paper = {(int32_t)lroundf(device.left), (int32_t)lroundf(device.top), (int32_t)lroundf(device.right),
	                       (int32_t)lroundf(device.bottom)};
	const int32_t shadow = scale_px(v, 3);
	const draw_color shade = rgb(0, 0, 0, 40);
	const ld_rect right = {paper.right, paper.top + shadow, paper.right + shadow, paper.bottom + shadow};
	const ld_rect below = {paper.left + shadow, paper.bottom, paper.right, paper.bottom + shadow};
	draw_list_fill_rect(rec, right, shade);
	draw_list_fill_rect(rec, below, shade);
	draw_list_fill_rect(rec, paper, fd_draw_colour(v->doc->paper, 255));

	if (v->show_grid && t.scale > 0.25f)
	{
		const draw_color minor = rgb(0xE8, 0xEB, 0xF0, 255);
		const draw_color major = rgb(0xD3, 0xD9, 0xE2, 255);
		for (int32_t x = -page.width / 2; x <= page.width / 2; x += FD_MINOR_GRID)
		{
			const ld_point p = {x, 0};
			const int32_t line = (int32_t)floorf(fd_to_device(t, p).x);
			const ld_rect r = {line, paper.top, line + 1, paper.bottom};
			draw_list_fill_rect(rec, r, x % FD_MAJOR_GRID == 0 ? major : minor);
		}
		for (int32_t y = -page.height / 2; y <= page.height / 2; y += FD_MINOR_GRID)
		{
			const ld_point p = {0, y};
			const int32_t line = (int32_t)floorf(fd_to_device(t, p).y);
			const ld_rect r = {paper.left, line, paper.right, line + 1};
			draw_list_fill_rect(rec, r, y % FD_MAJOR_GRID == 0 ? major : minor);
		}
	}
	draw_list_stroke_rect(rec, fd_rect_inflate(paper, 1, 1), 1, rgb(0xA6, 0xA7, 0xB2, 255));
}

static void paint_selection(const fd_view* v, draw_recorder* rec, fd_transform t)
{
	const draw_color accent = rgb(0x0F, 0x6C, 0xBD, 255);
	const float handle = scale_pxf(v, 4.0f);
	const int32_t radius = scale_px(v, 2);
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		const fd_object* o = find(v, v->selection[i]);
		if (o == NULL)
		{
			continue;
		}
		const fd_rectf bounds = fd_to_device_rect(t, fd_object_bounds(o));
		draw_list_stroke_rounded_rect(rec, fd_rectf_to_rect(bounds), radius, 1.0f, accent);
		if (v->selection_count > 1)
		{
			continue;
		}
		const int32_t count = fd_object_handle_count(o);
		for (int32_t h = 0; h < count; ++h)
		{
			const ld_pointf p = fd_to_device(t, fd_object_handle(o, h));
			const fd_rectf box = {p.x - handle, p.y - handle, p.x + handle, p.y + handle};
			const ld_rect r = fd_rectf_to_rect(box);
			draw_list_fill_rounded_rect(rec, r, radius, rgb(0xFF, 0xFF, 0xFF, 255));
			draw_list_stroke_rounded_rect(rec, r, radius, 1.4f, accent);
		}
	}
}

static void paint_caret(const fd_view* v, draw_recorder* rec, fd_transform t, draw_text_cache* text, dd_arena* scratch)
{
	if (v->editing == 0 || !v->caret_visible || text == NULL || scratch == NULL)
	{
		return;
	}
	const fd_object* o = find(v, v->editing);
	if (o == NULL)
	{
		return;
	}
	const ld_rect box = fd_label_rect(o, t);
	if (box.right <= box.left || box.bottom <= box.top)
	{
		return;
	}
	draw_font font = 0;
	if (!fd_label_font(text, o, t, &font))
	{
		return;
	}
	int32_t cx = box.left + (box.right - box.left) / 2;
	int32_t cy0;
	int32_t cy1;
	if (o->text_len == 0)
	{
		draw_font_info info;
		memset(&info, 0, sizeof info);
		if (draw_font_metrics(text, font, &info) != DD_OK || info.height <= 0)
		{
			return;
		}
		cy0 = box.top + ((box.bottom - box.top) - info.height) / 2;
		cy1 = cy0 + info.height;
	}
	else
	{
		const draw_text_layout* layout = NULL;
		if (draw_text_layout_build(text, scratch, font, DRAW_TEXT_MULTILINE_CENTRE, fd_object_text(o),
		                           box.right - box.left, box.bottom - box.top, &layout) != DD_OK ||
		    layout == NULL || layout->lines.len == 0)
		{
			return;
		}
		size_t li = 0;
		for (size_t i = 0; i < layout->lines.len; ++i)
		{
			const draw_line* l = &layout->lines.p[i];
			li = i;
			if (v->caret < l->end || (v->caret == l->end && l->paragraph_end != 0))
			{
				break;
			}
		}
		const draw_line* l = &layout->lines.p[li];
		if (l->glyph_count != 0)
		{
			const uint32_t off = v->caret;
			int32_t rel_x = 0;
			const dd_view_u32 offs = {&off, 1};
			const dd_slice_i32 xs = {&rel_x, 1};
			if (draw_text_caret_xs(layout, offs, xs) == DD_OK)
			{
				cx = box.left + (int32_t)lroundf(layout->glyphs.p[l->glyph_first].x) + rel_x;
			}
		}
		cy0 = box.top + (int32_t)lroundf(l->top);
		cy1 = box.top + (int32_t)lroundf(l->top + l->height);
	}
	const int32_t w = scale_px(v, 1) > 1 ? scale_px(v, 1) : 1;
	cx = clamp_i32(cx, box.left, box.right - w);
	cy0 = clamp_i32(cy0, box.top, box.bottom);
	cy1 = clamp_i32(cy1, cy0, box.bottom);
	if (cy1 > cy0)
	{
		const ld_rect caret_rect = {cx, cy0, cx + w, cy1};
		draw_list_fill_rect(rec, caret_rect, fd_draw_colour(o->style.text_colour, 255));
	}
}

void fd_view_paint(const fd_view* v, draw_recorder* rec, ld_rect pixels, draw_text_cache* text, dd_arena* scratch)
{
	const ld_rect all = {0, 0, v->viewport.width, v->viewport.height};
	draw_list_fill_rect(rec, offset_rect(all, pixels), rgb(0x7A, 0x7C, 0x86, 255));

	fd_transform t = fd_view_transform(v);
	t.offset_x += (float)pixels.left;
	t.offset_y += (float)pixels.top;
	paint_page(v, rec, t);
	fd_draw_objects(rec, v->doc, t, text, scratch);
	paint_selection(v, rec, t);

	if (v->band_active)
	{
		const ld_rect band = offset_rect(fd_rect_normalized(v->band), pixels);
		draw_list_fill_rect(rec, band, rgb(0x0F, 0x6C, 0xBD, 40));
		draw_list_stroke_rect(rec, band, 1, rgb(0x0F, 0x6C, 0xBD, 255));
	}
	paint_caret(v, rec, t, text, scratch);
}

/* ---- Scrolling and zoom --------------------------------------------------------------------------------------- */

static ld_point clamp_scroll(const fd_view* v, ld_point scroll)
{
	const int32_t max_x = v->extent.width - v->viewport.width;
	const int32_t max_y = v->extent.height - v->viewport.height;
	const ld_point p = {clamp_i32(scroll.x, 0, max_x > 0 ? max_x : 0), clamp_i32(scroll.y, 0, max_y > 0 ? max_y : 0)};
	return p;
}

static void update_scroll(fd_view* v)
{
	const fd_transform t = fd_view_transform(v);
	const ld_size page = v->doc->page;
	const int32_t margin = scale_px(v, FD_PAGE_MARGIN);
	v->extent.width = (int32_t)((float)page.width * t.scale) + margin * 2;
	v->extent.height = (int32_t)((float)page.height * t.scale) + margin * 2;
	v->scroll = clamp_scroll(v, v->scroll);
}

void fd_view_scroll_to(fd_view* v, ld_point scroll)
{
	scroll = clamp_scroll(v, scroll);
	if (scroll.x == v->scroll.x && scroll.y == v->scroll.y)
	{
		return;
	}
	v->scroll = scroll;
	update_scroll(v);
	invalidate(v);
}

static ld_point viewport_centre(const fd_view* v)
{
	const ld_point p = {v->viewport.width / 2, v->viewport.height / 2};
	return p;
}

void fd_view_set_zoom(fd_view* v, float zoom, ld_point anchor)
{
	zoom = zoom < min_zoom ? min_zoom : (zoom > max_zoom ? max_zoom : zoom);
	if (fabsf(zoom - v->zoom) < 1e-4f)
	{
		return;
	}
	/* Keep whatever sits under the anchor pinned there. */
	const ld_point pinned = fd_view_to_doc(v, anchor);
	v->zoom = zoom;
	update_scroll(v);
	const ld_pointf moved = fd_to_device(fd_view_transform(v), pinned);
	const ld_point target = {v->scroll.x + (int32_t)moved.x - anchor.x, v->scroll.y + (int32_t)moved.y - anchor.y};
	fd_view_scroll_to(v, target);
	update_scroll(v);
	invalidate(v);
	changed(v);
}

void fd_view_zoom_by(fd_view* v, float factor)
{
	fd_view_set_zoom(v, v->zoom * factor, viewport_centre(v));
}

void fd_view_zoom_to_fit(fd_view* v)
{
	const ld_size page = v->doc->page;
	const float base = (float)(v->dpi_scale * 96.0 / 100.0);
	const float margin = scale_pxf(v, (float)FD_PAGE_MARGIN) * 2.0f;
	const float across = fmaxf(1.0f, (float)v->viewport.width - margin);
	const float down = fmaxf(1.0f, (float)v->viewport.height - margin);
	fd_view_set_zoom(v, fminf(across / ((float)page.width * base), down / ((float)page.height * base)),
	                 viewport_centre(v));
}

void fd_view_wheel(fd_view* v, ld_point point, float delta, float notch, uint32_t mods)
{
	const float notches = notch > 0.0f ? delta / notch : 0.0f;
	if ((mods & FD_CONTROL) != 0)
	{
		fd_view_set_zoom(v, v->zoom * powf(zoom_step, -notches), point);
		return;
	}
	ld_point target = v->scroll;
	const int32_t step = (int32_t)(notches * (float)scale_px(v, 60));
	if ((mods & FD_SHIFT) != 0)
	{
		target.x += step;
	}
	else
	{
		target.y += step;
	}
	fd_view_scroll_to(v, target);
}

/* ---- The clipboard -------------------------------------------------------------------------------------------- */

void fd_view_copy_text(const fd_view* v, fd_text* out)
{
	fd_json_out w;
	fd_json_out_init(&w, out);
	fd_json_array(&w);
	for (uint32_t i = 0; i < v->selection_count; ++i)
	{
		const fd_object* o = find(v, v->selection[i]);
		if (o != NULL)
		{
			fd_object_to_json(o, &w);
		}
	}
	fd_json_end_array(&w);
}

bool fd_view_paste_text(fd_view* v, dd_string text)
{
	/* A label being typed holds its change open, which a paste would join. */
	if (text.len == 0 || v->editing != 0)
	{
		return false;
	}
	fd_json_doc json;
	if (fd_json_parse(text, v->alloc, &json, NULL) != DD_OK)
	{
		return false;
	}
	fd_object* pasted = NULL;
	uint32_t count = 0;
	const dd_status status = fd_objects_from_json(json.doc, txt_json_root(json.doc), v->alloc, &pasted, &count, NULL);
	fd_json_free(&json);
	if (status != DD_OK)
	{
		return false;
	}
	for (uint32_t i = 0; i < count; ++i)
	{
		fd_object_offset(&pasted[i], FD_MINOR_GRID, -FD_MINOR_GRID);
	}
	uint64_t first = 0;
	const bool added = fd_document_add_all(v->doc, pasted, count, &first);
	fd_objects_free(v->alloc, pasted, count);
	if (!added)
	{
		return false;
	}
	v->selection_count = 0;
	for (uint32_t i = 0; i < count; ++i)
	{
		push_selection(v, first + i);
	}
	invalidate(v);
	changed(v);
	return true;
}

/* ---- Interaction ---------------------------------------------------------------------------------------------- */

void fd_view_create_at(fd_view* v, fd_shape kind, ld_point device, uint32_t mods)
{
	fd_style style = v->style;
	if (fd_shape_linear(kind))
	{
		style.has_fill = false;
		style.end_arrow = kind == FD_SHAPE_ARROW;
	}
	const ld_point centre = snap_point(v, fd_view_to_doc(v, device), (mods & FD_ALT) != 0);
	const fd_object o = fd_object_make(kind, centred_rect(centre, FD_DEFAULT_WIDTH, FD_DEFAULT_HEIGHT), style);
	fd_document_begin_change(v->doc);
	const uint64_t id = fd_document_add(v->doc, &o);
	fd_document_commit_change(v->doc);
	fd_view_select(v, id, false);
	invalidate(v);
}

static void capture(fd_view* v)
{
	v->captured = true;
}

static void set_modifiers(fd_view* v, uint32_t mods)
{
	v->shift_held = (mods & FD_SHIFT) != 0;
	v->alt_held = (mods & FD_ALT) != 0;
}

static bool begin_drag_change(fd_view* v)
{
	fd_document_begin_change(v->doc);
	if (!v->doc->change_captured)
	{
		/* Nothing is edited yet, so a refused copy leaves no trace: a cancel would count as an edit. */
		fd_document_abandon_change(v->doc);
		return false;
	}
	v->drag_change = true;
	return true;
}

void fd_view_left_down(fd_view* v, ld_point point, uint32_t mods)
{
	fd_view_cancel_drag(v);
	set_modifiers(v, mods);
	const ld_point local = fd_view_to_doc(v, point);
	if (v->editing != 0)
	{
		/* A click inside the label being typed keeps it open; the caret goes to its end, as there is no text
		   measure to place it under the pointer. */
		fd_object* o = find(v, v->editing);
		if (o != NULL && fd_object_hit_test(o, local, fd_view_hit_tolerance(v)))
		{
			v->caret = o->text_len;
			v->caret_visible = true;
			invalidate(v);
			return;
		}
		fd_view_end_editing(v);
	}

	v->drag_origin = local;
	v->drag = FD_DRAG_NONE;
	v->drag_handle = 0;

	if (v->tool.kind != FD_TOOL_SELECT)
	{
		fd_style style = v->style;
		const bool text = v->tool.kind == FD_TOOL_TEXT;
		const bool linear = !text && fd_shape_linear(v->tool.shape);
		if (text)
		{
			style.has_fill = false;
			style.has_line = false;
		}
		else if (linear)
		{
			style.has_fill = false;
			style.end_arrow = v->tool.shape == FD_SHAPE_ARROW;
		}
		const fd_shape kind = text ? FD_SHAPE_RECTANGLE : v->tool.shape;
		if (!begin_drag_change(v))
		{
			return;
		}
		const ld_point start = fd_view_snap(v, local);
		const ld_rect bounds = {start.x, start.y, start.x, start.y};
		const fd_object o = fd_object_make(kind, bounds, style);
		v->selection_count = 0;
		push_selection(v, fd_document_add(v->doc, &o));
		v->drag = FD_DRAG_RESIZE;
		v->drag_handle = linear ? 1 : 4;
		v->drag_start = bounds;
		v->drag_origin = start;
		capture(v);
		invalidate(v);
		changed(v);
		return;
	}

	/* Resize handles win over everything else, for a single selection. */
	if (v->selection_count == 1)
	{
		const fd_object* o = fd_view_primary(v);
		const int32_t handle = o != NULL ? fd_view_handle_at(v, o, local) : -1;
		if (handle >= 0)
		{
			if (!begin_drag_change(v))
			{
				return;
			}
			v->drag = FD_DRAG_RESIZE;
			v->drag_handle = handle;
			v->drag_start = o->position;
			capture(v);
			return;
		}
	}

	const uint64_t hit = fd_document_object_at(v->doc, local, fd_view_hit_tolerance(v));
	if (hit != 0)
	{
		const bool add = (mods & FD_SHIFT) != 0;
		const bool selected = fd_view_is_selected(v, hit);
		if (add && selected)
		{
			remove_from_selection(v, hit);
		}
		else if (!selected)
		{
			fd_view_select(v, hit, add);
		}
		if (v->selection_count != 0 && begin_drag_change(v))
		{
			const bool copying = (mods & FD_CONTROL) != 0;
			v->drag_selection_count = 0;
			if (copying && !keep_drag_selection(v))
			{
				/* Without the originals to give back, a cancel would leave nothing selected: no copy is made. */
				fd_document_abandon_change(v->doc);
				v->drag_change = false;
			}
			else
			{
				if (copying)
				{
					fd_view_duplicate_selection(v);
				}
				v->drag = FD_DRAG_MOVE;
				const fd_object* primary = fd_view_primary(v);
				if (primary != NULL)
				{
					v->drag_start = primary->position;
				}
				capture(v);
			}
		}
		invalidate(v);
		changed(v);
		return;
	}

	if ((mods & FD_SHIFT) == 0)
	{
		fd_view_clear_selection(v);
	}
	v->drag = FD_DRAG_BAND;
	v->band_active = true;
	const ld_rect band = {point.x, point.y, point.x, point.y};
	v->band = band;
	capture(v);
}

static fd_cursor handle_cursor(int32_t handle)
{
	if (handle == 1 || handle == 5)
	{
		return FD_CURSOR_SIZE_V;
	}
	if (handle == 3 || handle == 7)
	{
		return FD_CURSOR_SIZE_H;
	}
	return FD_CURSOR_HAND;
}

void fd_view_mouse_move(fd_view* v, ld_point point, uint32_t mods)
{
	set_modifiers(v, mods);
	const ld_point local = fd_view_to_doc(v, point);
	switch (v->drag)
	{
	case FD_DRAG_NONE:
	{
		fd_cursor cursor = FD_CURSOR_ARROW;
		switch (v->tool.kind)
		{
		case FD_TOOL_TEXT: cursor = FD_CURSOR_TEXT; break;
		case FD_TOOL_SHAPE: cursor = FD_CURSOR_HAND; break;
		case FD_TOOL_SELECT:
		{
			const fd_object* primary = v->selection_count == 1 ? fd_view_primary(v) : NULL;
			const int32_t handle = primary != NULL ? fd_view_handle_at(v, primary, local) : -1;
			if (handle >= 0)
			{
				cursor = handle_cursor(handle);
			}
			else if (fd_view_is_selected(v, fd_document_object_at(v->doc, local, fd_view_hit_tolerance(v))))
			{
				cursor = FD_CURSOR_HAND;
			}
			break;
		}
		}
		v->cursor = cursor;
		break;
	}
	case FD_DRAG_BAND:
		v->band.right = point.x;
		v->band.bottom = point.y;
		invalidate(v);
		break;
	case FD_DRAG_MOVE:
	{
		v->cursor = FD_CURSOR_HAND;
		const fd_object* primary = fd_view_primary(v);
		if (primary == NULL)
		{
			break;
		}
		/* Snap the object the drag started on; everything else follows it. */
		const ld_point raw = {v->drag_start.left + local.x - v->drag_origin.x,
		                      v->drag_start.top + local.y - v->drag_origin.y};
		const ld_point wanted = fd_view_snap(v, raw);
		const int32_t dx = wanted.x - primary->position.left;
		const int32_t dy = wanted.y - primary->position.top;
		if (dx == 0 && dy == 0)
		{
			break;
		}
		for (uint32_t i = 0; i < v->selection_count; ++i)
		{
			fd_object* o = find(v, v->selection[i]);
			if (o != NULL)
			{
				fd_object_offset(o, dx, dy);
			}
		}
		invalidate(v);
		break;
	}
	case FD_DRAG_RESIZE:
	{
		fd_object* primary = fd_view_primary(v);
		if (primary == NULL)
		{
			break;
		}
		v->cursor = handle_cursor(v->drag_handle);
		ld_point target = fd_view_snap(v, local);
		/* Shift keeps a shape square, pivoting on the opposite corner. */
		if ((mods & FD_SHIFT) != 0 && !fd_shape_linear(primary->kind))
		{
			target = fd_square_corner_target(v->drag_start, v->drag_handle, target);
		}
		fd_object_move_handle(primary, v->drag_handle, target);
		invalidate(v);
		break;
	}
	}
}

static void end_drag_change(fd_view* v)
{
	if (!v->drag_change)
	{
		return;
	}
	v->drag_change = false;
	v->drag_selection_count = 0;
	fd_document_commit_change(v->doc);
}

void fd_view_cancel_drag(fd_view* v)
{
	if (!v->captured)
	{
		return;
	}
	if (v->drag_change)
	{
		fd_document_cancel_change(v->doc);
		v->drag_change = false;
		restore_drag_selection(v);
		keep_existing_selection(v);
		update_scroll(v);
	}
	v->drag_selection_count = 0;
	v->captured = false;
	v->drag = FD_DRAG_NONE;
	v->band_active = false;
	v->cursor = FD_CURSOR_ARROW;
	invalidate(v);
	changed(v);
}

void fd_view_left_up(fd_view* v, ld_point point, uint32_t mods)
{
	set_modifiers(v, mods);
	const fd_drag drag = v->drag;
	v->drag = FD_DRAG_NONE;
	v->captured = false;

	if (drag == FD_DRAG_BAND)
	{
		v->band_active = false;
		/* The release is where the band ends, even when no move came before it. */
		v->band.right = point.x;
		v->band.bottom = point.y;
		const ld_rect device = fd_rect_normalized(v->band);
		const fd_transform t = fd_view_transform(v);
		const ld_pointf a = {(float)device.left, (float)device.top};
		const ld_pointf b = {(float)device.right, (float)device.bottom};
		const ld_point corner = fd_to_doc(t, a);
		const ld_point opposite = fd_to_doc(t, b);
		const ld_rect area = {corner.x, corner.y, opposite.x, opposite.y};
		for (uint32_t i = 0; i < v->doc->count; ++i)
		{
			if (fd_object_within(&v->doc->objects[i], area))
			{
				add_to_selection(v, v->doc->objects[i].id);
			}
		}
		invalidate(v);
		changed(v);
		return;
	}

	if (drag == FD_DRAG_RESIZE && v->tool.kind != FD_TOOL_SELECT && v->selection_count != 0)
	{
		const uint64_t id = v->selection[0];
		/* A click without a drag places a default-sized object instead. */
		fd_object* o = find(v, id);
		if (o != NULL)
		{
			const ld_rect fixed = fd_rect_normalized(o->position);
			if (fixed.right - fixed.left < 8 && fixed.bottom - fixed.top < 8)
			{
				o->position = centred_rect(v->drag_origin, FD_DEFAULT_WIDTH, FD_DEFAULT_HEIGHT);
			}
		}
		const bool was_text = v->tool.kind == FD_TOOL_TEXT;
		v->tool.kind = FD_TOOL_SELECT;
		v->tool.shape = FD_SHAPE_RECTANGLE;
		end_drag_change(v);
		if (was_text)
		{
			fd_view_begin_editing(v, id);
		}
		invalidate(v);
		changed(v);
		return;
	}

	end_drag_change(v);
	if (drag != FD_DRAG_NONE)
	{
		changed(v);
	}
	fd_view_mouse_move(v, point, mods);
}

void fd_view_double_click(fd_view* v, ld_point point, uint32_t mods)
{
	(void)mods;
	const uint64_t id = fd_document_object_at(v->doc, fd_view_to_doc(v, point), fd_view_hit_tolerance(v));
	if (id == 0)
	{
		return;
	}
	fd_view_select(v, id, false);
	fd_view_begin_editing(v, id);
}

void fd_view_context(fd_view* v, ld_point point)
{
	if (point.x >= 0 && point.y >= 0)
	{
		const uint64_t hit = fd_document_object_at(v->doc, fd_view_to_doc(v, point), fd_view_hit_tolerance(v));
		if (hit != 0 && !fd_view_is_selected(v, hit))
		{
			fd_view_select(v, hit, false);
		}
	}
}

void fd_view_begin_editing(fd_view* v, uint64_t id)
{
	const fd_object* o = find(v, id);
	if (o == NULL)
	{
		return;
	}
	const uint32_t caret = o->text_len;
	fd_view_end_editing(v);
	fd_document_begin_change(v->doc);
	v->text_change = true;
	v->editing = id;
	v->caret = caret;
	v->caret_visible = true;
	invalidate(v);
}

void fd_view_end_editing(fd_view* v)
{
	if (v->editing == 0)
	{
		return;
	}
	v->editing = 0;
	if (v->text_change)
	{
		v->text_change = false;
		fd_document_commit_change(v->doc);
	}
	invalidate(v);
	changed(v);
}

static void erase_text(fd_object* o, uint32_t from, uint32_t to)
{
	memmove(&o->text[from], &o->text[to], o->text_len - to);
	o->text_len -= to - from;
}

void fd_view_char(fd_view* v, uint32_t code_point)
{
	fd_object* o = find(v, v->editing);
	if (o == NULL)
	{
		return;
	}
	if (code_point == 8)
	{
		if (v->caret == 0)
		{
			return;
		}
		const uint32_t start = fd_utf8_previous(fd_object_text(o), v->caret);
		erase_text(o, start, v->caret);
		v->caret = start;
	}
	else if (code_point == '\r' || code_point == '\n' || code_point == '\t')
	{
		fd_view_end_editing(v);
		return;
	}
	else if (code_point >= ' ')
	{
		uint8_t bytes[4];
		const uint32_t n = fd_utf8_encode(code_point, bytes);
		/* A label is capped: what would pass the cap is not typed. */
		if (n == 0 || o->text_len + n > FD_LABEL_CAPACITY)
		{
			return;
		}
		memmove(&o->text[v->caret + n], &o->text[v->caret], o->text_len - v->caret);
		memcpy(&o->text[v->caret], bytes, n);
		o->text_len += n;
		v->caret += n;
	}
	else
	{
		return;
	}
	v->caret_visible = true;
	invalidate(v);
}

void fd_view_text(fd_view* v, dd_string text)
{
	size_t at = 0;
	while (at < text.len && v->editing != 0)
	{
		fd_view_char(v, fd_utf8_decode(text, &at));
	}
}

bool fd_view_key_down(fd_view* v, fd_key key, uint32_t mods)
{
	fd_object* o = find(v, v->editing);
	if (o != NULL)
	{
		switch (key)
		{
		case FD_KEY_ESCAPE: fd_view_end_editing(v); return true;
		case FD_KEY_LEFT: v->caret = fd_utf8_previous(fd_object_text(o), v->caret); break;
		case FD_KEY_RIGHT: v->caret = fd_utf8_next(fd_object_text(o), v->caret); break;
		case FD_KEY_HOME: v->caret = 0; break;
		case FD_KEY_END: v->caret = o->text_len; break;
		case FD_KEY_DELETE:
			if (v->caret < o->text_len)
			{
				erase_text(o, v->caret, fd_utf8_next(fd_object_text(o), v->caret));
			}
			break;
		/* Backspace, Enter and Tab come as keys, not as characters. */
		case FD_KEY_BACKSPACE: fd_view_char(v, 8); return true;
		case FD_KEY_ENTER:
		case FD_KEY_TAB: fd_view_end_editing(v); return true;
		case FD_KEY_UP:
		case FD_KEY_DOWN:
		case FD_KEY_F2:
		case FD_KEY_OTHER: return false;
		}
		v->caret_visible = true;
		invalidate(v);
		return true;
	}

	const int32_t step = (mods & FD_SHIFT) != 0 ? 1 : FD_MINOR_GRID;
	switch (key)
	{
	case FD_KEY_ESCAPE: fd_view_command(v, FD_CMD_CANCEL); return true;
	case FD_KEY_LEFT: fd_view_nudge_selection(v, -step, 0); return true;
	case FD_KEY_RIGHT: fd_view_nudge_selection(v, step, 0); return true;
	case FD_KEY_UP: fd_view_nudge_selection(v, 0, step); return true;
	case FD_KEY_DOWN: fd_view_nudge_selection(v, 0, -step); return true;
	case FD_KEY_F2:
		if (v->selection_count == 1)
		{
			fd_view_begin_editing(v, v->selection[0]);
			return true;
		}
		return false;
	case FD_KEY_HOME:
	case FD_KEY_END:
	case FD_KEY_DELETE:
	case FD_KEY_BACKSPACE:
	case FD_KEY_ENTER:
	case FD_KEY_TAB:
	case FD_KEY_OTHER: return false;
	}
	return false;
}

void fd_view_caret_tick(fd_view* v)
{
	if (v->editing == 0)
	{
		return;
	}
	v->caret_visible = !v->caret_visible;
	invalidate(v);
}

/* ---- Commands ------------------------------------------------------------------------------------------------- */

static void undo_redo(fd_view* v, bool undo)
{
	fd_view_end_editing(v);
	const bool moved = undo ? fd_document_undo(v->doc) : fd_document_redo(v->doc);
	if (!moved)
	{
		return;
	}
	/* Ids outlive the snapshot swap, so the selection survives. */
	keep_existing_selection(v);
	update_scroll(v);
	invalidate(v);
	changed(v);
}

static void reorder(fd_view* v, fd_command command)
{
	if (v->selection_count != 1)
	{
		return;
	}
	const uint64_t target = v->selection[0];
	fd_document_begin_change(v->doc);
	if (command == FD_CMD_OBJECT_FRONT)
	{
		fd_document_move_to_front(v->doc, target);
	}
	else if (command == FD_CMD_OBJECT_BACK)
	{
		fd_document_move_to_back(v->doc, target);
	}
	else if (command == FD_CMD_OBJECT_FORWARD)
	{
		fd_document_move_forward(v->doc, target);
	}
	else
	{
		fd_document_move_backward(v->doc, target);
	}
	fd_document_commit_change(v->doc);
	invalidate(v);
	changed(v);
}

static void set_page(fd_view* v, int32_t index)
{
	fd_document_begin_change(v->doc);
	fd_document_set_page(v->doc, fd_page_size(index));
	fd_document_commit_change(v->doc);
	update_scroll(v);
	invalidate(v);
	changed(v);
}

bool fd_view_command(fd_view* v, fd_command command)
{
	/* While a label is being typed the edit commands belong to the text. */
	if (v->editing != 0)
	{
		if (command == FD_CMD_EDIT_CLEAR)
		{
			fd_view_key_down(v, FD_KEY_DELETE, 0);
			return true;
		}
		if (command == FD_CMD_EDIT_CUT || command == FD_CMD_EDIT_PASTE || command == FD_CMD_EDIT_DUPLICATE ||
		    command == FD_CMD_EDIT_SELECT_ALL)
		{
			return true;
		}
	}

	switch (command)
	{
	case FD_CMD_EDIT_UNDO: undo_redo(v, true); return true;
	case FD_CMD_EDIT_REDO: undo_redo(v, false); return true;
	case FD_CMD_EDIT_SELECT_ALL: fd_view_select_all(v); return true;
	case FD_CMD_EDIT_CLEAR: fd_view_delete_selection(v); return true;
	case FD_CMD_EDIT_DUPLICATE: fd_view_duplicate_selection(v); return true;
	case FD_CMD_EDIT_COPY:
		/* The caller has put fd_view_copy_text on the clipboard. */
		return true;
	case FD_CMD_EDIT_CUT: fd_view_delete_selection(v); return true;
	case FD_CMD_EDIT_TEXT:
		if (v->selection_count == 1)
		{
			fd_view_begin_editing(v, v->selection[0]);
		}
		return true;
	case FD_CMD_VIEW_GRID:
		v->show_grid = !v->show_grid;
		invalidate(v);
		changed(v);
		return true;
	case FD_CMD_VIEW_SNAP:
		v->snap = !v->snap;
		changed(v);
		return true;
	case FD_CMD_VIEW_ZOOM_IN: fd_view_zoom_by(v, zoom_step); return true;
	case FD_CMD_VIEW_ZOOM_OUT: fd_view_zoom_by(v, 1.0f / zoom_step); return true;
	case FD_CMD_VIEW_ZOOM_FIT: fd_view_zoom_to_fit(v); return true;
	case FD_CMD_VIEW_ZOOM_ACTUAL: fd_view_set_zoom(v, 1.0f, viewport_centre(v)); return true;
	case FD_CMD_ALIGN_LEFT:
	case FD_CMD_ALIGN_CENTRE:
	case FD_CMD_ALIGN_RIGHT:
	case FD_CMD_ALIGN_TOP:
	case FD_CMD_ALIGN_MIDDLE:
	case FD_CMD_ALIGN_BOTTOM: fd_view_align_selection(v, command); return true;
	case FD_CMD_OBJECT_FRONT:
	case FD_CMD_OBJECT_BACK:
	case FD_CMD_OBJECT_FORWARD:
	case FD_CMD_OBJECT_BACKWARD: reorder(v, command); return true;
	case FD_CMD_PAGE_LETTER_LANDSCAPE:
	case FD_CMD_PAGE_LETTER_PORTRAIT:
	case FD_CMD_PAGE_A4_LANDSCAPE:
	case FD_CMD_PAGE_A4_PORTRAIT:
	case FD_CMD_PAGE_A3_LANDSCAPE: set_page(v, (int32_t)command - (int32_t)FD_CMD_PAGE_LETTER_LANDSCAPE); return true;
	case FD_CMD_CANCEL:
		fd_view_end_editing(v);
		fd_view_cancel_drag(v);
		v->tool.kind = FD_TOOL_SELECT;
		v->tool.shape = FD_SHAPE_RECTANGLE;
		invalidate(v);
		changed(v);
		return true;
	/* The window's: the clipboard's paste, the paper's colour picker, files, tabs and the rest. */
	case FD_CMD_EDIT_PASTE:
	case FD_CMD_VIEW_PAPER_COLOUR:
	case FD_CMD_NONE:
	case FD_CMD_FILE_NEW:
	case FD_CMD_FILE_OPEN:
	case FD_CMD_FILE_CLOSE:
	case FD_CMD_FILE_SAVE:
	case FD_CMD_FILE_SAVE_AS:
	case FD_CMD_FILE_EXPORT_PNG:
	case FD_CMD_FILE_PRINT:
	case FD_CMD_APP_EXIT:
	case FD_CMD_VIEW_SIDEBAR:
	case FD_CMD_WINDOW_NEXT_TAB:
	case FD_CMD_WINDOW_PREV_TAB:
	case FD_CMD_APP_ABOUT: return false;
	}
	return false;
}

void fd_view_command_state(const fd_view* v, fd_command command, bool clipboard_has_text, bool* enabled, bool* checked)
{
	*enabled = true;
	*checked = false;
	const bool editing = v->editing != 0;
	switch (command)
	{
	case FD_CMD_PAGE_LETTER_LANDSCAPE:
	case FD_CMD_PAGE_LETTER_PORTRAIT:
	case FD_CMD_PAGE_A4_LANDSCAPE:
	case FD_CMD_PAGE_A4_PORTRAIT:
	case FD_CMD_PAGE_A3_LANDSCAPE:
	{
		const ld_size size = fd_page_size((int32_t)command - (int32_t)FD_CMD_PAGE_LETTER_LANDSCAPE);
		*checked = v->doc->page.width == size.width && v->doc->page.height == size.height;
		break;
	}
	/* Invoking either ends the label first, so an open edit still counts. */
	case FD_CMD_EDIT_UNDO: *enabled = fd_document_can_undo(v->doc) || editing; break;
	case FD_CMD_EDIT_REDO: *enabled = fd_document_can_redo(v->doc) || editing; break;
	case FD_CMD_EDIT_CLEAR:
	case FD_CMD_EDIT_COPY:
	case FD_CMD_EDIT_CUT:
	case FD_CMD_EDIT_DUPLICATE: *enabled = v->selection_count != 0; break;
	case FD_CMD_EDIT_TEXT:
	case FD_CMD_OBJECT_FRONT:
	case FD_CMD_OBJECT_BACK:
	case FD_CMD_OBJECT_FORWARD:
	case FD_CMD_OBJECT_BACKWARD: *enabled = v->selection_count == 1; break;
	case FD_CMD_ALIGN_LEFT:
	case FD_CMD_ALIGN_CENTRE:
	case FD_CMD_ALIGN_RIGHT:
	case FD_CMD_ALIGN_TOP:
	case FD_CMD_ALIGN_MIDDLE:
	case FD_CMD_ALIGN_BOTTOM: *enabled = v->selection_count > 1; break;
	case FD_CMD_EDIT_PASTE: *enabled = clipboard_has_text; break;
	case FD_CMD_EDIT_SELECT_ALL: *enabled = v->doc->count != 0; break;
	case FD_CMD_VIEW_GRID: *checked = v->show_grid; break;
	case FD_CMD_VIEW_SNAP: *checked = v->snap; break;
	case FD_CMD_NONE:
	case FD_CMD_FILE_NEW:
	case FD_CMD_FILE_OPEN:
	case FD_CMD_FILE_CLOSE:
	case FD_CMD_FILE_SAVE:
	case FD_CMD_FILE_SAVE_AS:
	case FD_CMD_FILE_EXPORT_PNG:
	case FD_CMD_FILE_PRINT:
	case FD_CMD_APP_EXIT:
	case FD_CMD_VIEW_ZOOM_IN:
	case FD_CMD_VIEW_ZOOM_OUT:
	case FD_CMD_VIEW_ZOOM_ACTUAL:
	case FD_CMD_VIEW_ZOOM_FIT:
	case FD_CMD_VIEW_PAPER_COLOUR:
	case FD_CMD_VIEW_SIDEBAR:
	case FD_CMD_WINDOW_NEXT_TAB:
	case FD_CMD_WINDOW_PREV_TAB:
	case FD_CMD_APP_ABOUT:
	case FD_CMD_CANCEL: break;
	}
}
