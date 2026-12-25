/* Objects drawn through draw's recorder, and the page rastered alone for an export or a print. */

#include "fd.h"

#include "libdesktop/draw/atlas.h"
#include "libdesktop/draw/raster.h"
#include "libdesktop/draw/text.h"

#include <math.h>
#include <string.h>

static const float pi = 3.14159265358979f;

uint32_t fd_capsule(ld_pointf from, ld_pointf to, float width, ld_pointf out[FD_CAPSULE_POINTS])
{
	const float half = fmaxf(0.05f, width * 0.5f);
	const float angle = atan2f(to.y - from.y, to.x - from.x);
	/* Each end keeps within a tenth of a pixel of its arc. */
	const float step = 2.0f * acosf(fmaxf(0.0f, 1.0f - 0.1f / half));
	int32_t steps = step > 0.0f ? (int32_t)ceilf(pi / step) : 64;
	steps = steps < 4 ? 4 : (steps > 64 ? 64 : steps);
	uint32_t n = 0;
	for (int end = 0; end < 2; ++end)
	{
		const ld_pointf centre = end == 0 ? to : from;
		const float start = end == 0 ? angle - pi / 2.0f : angle + pi / 2.0f;
		for (int32_t i = 0; i <= steps; ++i)
		{
			const float turn = start + pi * (float)i / (float)steps;
			out[n].x = centre.x + cosf(turn) * half;
			out[n].y = centre.y + sinf(turn) * half;
			n++;
		}
	}
	return n;
}

static draw_pointf_view points_of(const ld_pointf* p, size_t n)
{
	draw_pointf_view v = {p, n};
	return v;
}

/* Closed contours as polygons in the style; open ones, where there is a border, as a capsule a segment. */
static void draw_path(draw_recorder* rec, const fd_path* path, const draw_polygon_style* style, bool filled,
                      bool bordered)
{
	ld_pointf capsule[FD_CAPSULE_POINTS];
	for (uint32_t ci = 0; ci < path->contour_count; ++ci)
	{
		const fd_contour* c = &path->contours[ci];
		if (c->count < 2)
		{
			continue;
		}
		const ld_pointf* points = &path->points[c->first];
		if (c->closed)
		{
			if (filled || bordered)
			{
				draw_list_polygon(rec, points_of(points, c->count), style);
			}
		}
		else if (bordered)
		{
			draw_polygon_style ink = {draw_paint_solid(style->border), draw_color_rgba8(0, 0, 0, 0), 0.0f, false};
			for (uint32_t i = 1; i < c->count; ++i)
			{
				const uint32_t n = fd_capsule(points[i - 1], points[i], style->border_width, capsule);
				draw_list_polygon(rec, points_of(capsule, n), &ink);
			}
		}
	}
}

void fd_draw_object(draw_recorder* rec, const fd_object* o, fd_transform t)
{
	fd_path path;
	fd_path_clear(&path);
	fd_object_build_path(o, t, &path);
	if (fd_path_empty(&path))
	{
		return;
	}
	const bool linear = fd_shape_linear(o->kind);
	const fd_style* s = &o->style;
	const draw_color none = draw_color_rgba8(0, 0, 0, 0);
	draw_polygon_style style = {draw_paint_solid(none), none, 0.0f, false};
	const bool filled = s->has_fill && !linear;
	const bool bordered = s->has_line && s->line_width > 0;
	if (filled)
	{
		const draw_color from = fd_draw_colour(s->fill, 255);
		if (s->gradient)
		{
			/* From the fill colour at the top or left edge to the end colour at the bottom or right. */
			const fd_rectf b = fd_to_device_rect(t, o->position);
			const ld_pointf start = {b.left, b.top};
			const ld_pointf end_right = {b.right, b.top};
			const ld_pointf end_down = {b.left, b.bottom};
			style.fill = draw_paint_linear(start, from, s->direction == FD_GRADIENT_RIGHT ? end_right : end_down,
			                               fd_draw_colour(s->fill_end, 255));
		}
		else
		{
			style.fill = draw_paint_solid(from);
		}
	}
	if (bordered)
	{
		style.border = fd_draw_colour(s->line, 255);
		style.border_width = fmaxf(1.0f, fd_to_device_length(t, s->line_width));
	}
	draw_path(rec, &path, &style, filled, bordered);

	if (!linear || (!s->start_arrow && !s->end_arrow))
	{
		return;
	}
	const ld_point a = {o->position.left, o->position.top};
	const ld_point b = {o->position.right, o->position.bottom};
	const ld_pointf start = fd_to_device(t, a);
	const ld_pointf end = fd_to_device(t, b);
	const float size = fmaxf(5.0f, fd_to_device_length(t, fd_arrow_size(s)));
	const draw_polygon_style head = {draw_paint_solid(fd_draw_colour(s->line, 255)), none, 0.0f, false};
	ld_pointf tri[3];
	if (s->end_arrow && fd_build_arrow_head(end, start, size, tri))
	{
		draw_list_polygon(rec, points_of(tri, 3), &head);
	}
	if (s->start_arrow && fd_build_arrow_head(start, end, size, tri))
	{
		draw_list_polygon(rec, points_of(tri, 3), &head);
	}
}

bool fd_label_font(draw_text_cache* text, const fd_object* o, fd_transform t, draw_font* out)
{
	if (text == NULL || o == NULL || out == NULL)
	{
		return false;
	}
	const float px = (float)o->style.font_size * (100.0f / 72.0f) * t.scale;
	draw_font_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.family = dd_string_cstr("sans-serif");
	desc.size = px >= 1.0f ? px : 1.0f;
	desc.weight = 400;
	return draw_font_make(text, &desc, out) == DD_OK && *out != 0;
}

static void draw_label(draw_recorder* rec, const fd_object* o, fd_transform t, draw_text_cache* text, dd_arena* scratch)
{
	if (o->text_len == 0 || text == NULL || scratch == NULL)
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
	const draw_text_layout* layout = NULL;
	if (draw_text_layout_build(text, scratch, font, DRAW_TEXT_MULTILINE_CENTRE, fd_object_text(o), box.right - box.left,
	                           box.bottom - box.top, &layout) != DD_OK ||
	    layout == NULL)
	{
		return;
	}
	const ld_point origin = {box.left, box.top};
	const draw_highlight_view no_highlights = {NULL, 0};
	draw_list_clip_push(rec, box);
	draw_list_text(rec, layout, origin, fd_draw_colour(o->style.text_colour, 255), no_highlights);
	draw_list_clip_pop(rec);
}

void fd_draw_objects(draw_recorder* rec, const fd_document* d, fd_transform t, draw_text_cache* text, dd_arena* scratch)
{
	for (uint32_t i = 0; i < d->count; ++i)
	{
		fd_draw_object(rec, &d->objects[i], t);
		draw_label(rec, &d->objects[i], t, text, scratch);
	}
}

void fd_image_free(const dd_allocator* alloc, fd_image* image)
{
	if (image->pixels != NULL)
	{
		dd_free(alloc, image->pixels, image->size);
	}
	memset(image, 0, sizeof *image);
}

/* The labels' text cache and glyph atlas for one page, made from host; both null where there is no host. */
typedef struct page_text
{
	draw_text_cache* cache;
	draw_atlas* atlas;
} page_text;

static dd_status page_text_make(const draw_text_host* host, const dd_allocator* alloc, page_text* out)
{
	memset(out, 0, sizeof *out);
	if (host == NULL)
	{
		return DD_OK;
	}
	draw_text_cache_config cache_config;
	memset(&cache_config, 0, sizeof cache_config);
	cache_config.fonts = 64;
	cache_config.entries = 1024;
	cache_config.arena_bytes = (size_t)1024 * 1024;
	/* A label holds at most FD_LABEL_CAPACITY bytes, so at most as many glyphs and lines. */
	cache_config.scratch_glyphs = 4096;
	cache_config.scratch_lines = 512;
	dd_status status = draw_text_cache_create(host, &cache_config, alloc, &out->cache);
	if (status != DD_OK)
	{
		out->cache = NULL;
		return status;
	}
	draw_atlas_config atlas_config;
	memset(&atlas_config, 0, sizeof atlas_config);
	atlas_config.initial_side = 512;
	atlas_config.max_side = 2048;
	atlas_config.colour_max_side = 0;
	atlas_config.max_glyph_side = 1024;
	atlas_config.entries = 4096;
	status = draw_atlas_create(host, &atlas_config, alloc, &out->atlas);
	if (status != DD_OK)
	{
		out->atlas = NULL;
		draw_text_cache_destroy(out->cache, alloc);
		out->cache = NULL;
		return status;
	}
	draw_atlas_frame_begin(out->atlas);
	return DD_OK;
}

static void page_text_free(page_text* text, const dd_allocator* alloc)
{
	draw_atlas_destroy(text->atlas, alloc);
	draw_text_cache_destroy(text->cache, alloc);
	memset(text, 0, sizeof *text);
}

dd_status fd_render_document(const fd_document* d, int32_t dpi, const draw_text_host* text, const dd_allocator* alloc,
                             fd_image* out, dd_error* error)
{
	const int64_t w = (int64_t)d->page.width * dpi / 100;
	const int64_t h = (int64_t)d->page.height * dpi / 100;
	if (w <= 0 || h <= 0 || w > 32768 || h > 32768)
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("the page is too large to draw"));
	}
	size_t stride = 0;
	size_t size = 0;
	if (!dd_image_layout(DD_PIXEL_BGRA8, (int32_t)w, (int32_t)h, &stride, &size))
	{
		return dd_fail(error, DD_INVALID_ARGUMENT, dd_string_cstr("the page is too large to draw"));
	}
	page_text labels;
	const dd_status made = page_text_make(text, alloc, &labels);
	if (made != DD_OK)
	{
		return dd_fail(error, made, dd_string_cstr("the page's labels could not be set"));
	}
	uint8_t* pixels = (uint8_t*)dd_alloc(alloc, size);
	if (pixels == NULL)
	{
		page_text_free(&labels, alloc);
		return dd_fail(error, DD_NO_MEMORY, dd_string_cstr("not enough memory to draw the page"));
	}

	dd_arena arena;
	dd_arena_init_growable(&arena, alloc, 256 * 1024);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	const ld_rect all = {0, 0, (int32_t)w, (int32_t)h};
	draw_list_clear(&rec, all, fd_draw_colour(d->paper, 255));
	const float scale = (float)dpi / 100.0f;
	const fd_transform t = {scale, (float)d->page.width * 0.5f * scale, (float)d->page.height * 0.5f * scale};
	fd_draw_objects(&rec, d, t, labels.cache, labels.cache != NULL ? &arena : NULL);
	dd_status status = draw_list_end(&rec);
	if (status == DD_OK)
	{
		draw_frame frame;
		memset(&frame, 0, sizeof frame);
		frame.target.pixels = pixels;
		frame.target.stride = (ptrdiff_t)stride;
		frame.target.width = (int32_t)w;
		frame.target.height = (int32_t)h;
		frame.target.format = DD_PIXEL_BGRA8;
		frame.damage = all;
		frame.list = &list;
		frame.atlas = labels.atlas;
		frame.kernels = DRAW_KERNELS_BEST;
		draw_stats stats;
		memset(&stats, 0, sizeof stats);
		status = draw_raster(&frame, &arena, &stats);
	}
	dd_arena_free(&arena);
	page_text_free(&labels, alloc);
	if (status != DD_OK)
	{
		dd_free(alloc, pixels, size);
		return dd_fail(error, status, dd_string_cstr("the page could not be drawn"));
	}
	out->pixels = pixels;
	out->size = size;
	out->width = (int32_t)w;
	out->height = (int32_t)h;
	out->stride = stride;
	return DD_OK;
}
