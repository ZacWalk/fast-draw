#include "dd_test.h"
#include "fd.h"
#include "fd_test_temp.h"

#include "libdesktop/draw/raster.h"
#include "libdesktop/draw/surface.h"
#include "libdesktop/draw/test_host.h"
#include "libdesktop/sys/path.h"

#include <libfiles/encode.h>
#include <png.h>

#include <stdlib.h>
#include <string.h>

typedef struct test_surface
{
	uint8_t* memory;
	size_t memory_size;
	dd_image_slice slice;
} test_surface;

static bool make_surface(dd_test* t, int32_t width, int32_t height, uint32_t colour, test_surface* out)
{
	memset(out, 0, sizeof *out);
	size_t stride = 0;
	size_t size = 0;
	if (!DD_EXPECT(t, draw_surface_layout(DD_PIXEL_BGRA8, width, height, &stride, &size)))
	{
		return false;
	}
	out->memory = (uint8_t*)dd_alloc(t->alloc, size);
	if (!DD_EXPECT(t, out->memory != NULL))
	{
		return false;
	}
	out->memory_size = size;
	if (!DD_EXPECT_OK(t, draw_surface_make(dd_slice_u8_make(out->memory, size), DD_PIXEL_BGRA8, width, height,
	                                       &out->slice)))
	{
		dd_free(t->alloc, out->memory, out->memory_size);
		memset(out, 0, sizeof *out);
		return false;
	}
	DD_EXPECT_OK(t, draw_surface_clear(out->slice, colour));
	return true;
}

static void free_surface(const dd_allocator* alloc, test_surface* s)
{
	if (s->memory != NULL)
	{
		dd_free(alloc, s->memory, s->memory_size);
	}
	memset(s, 0, sizeof *s);
}

static uint32_t pixel_at(dd_test* t, const dd_image_slice* s, int32_t x, int32_t y)
{
	uint32_t px = 0;
	DD_EXPECT_OK(t, draw_surface_get_pixel(dd_image_slice_view(*s), x, y, &px));
	return px;
}

static bool near_argb(uint32_t actual, uint32_t expected, int32_t tolerance)
{
	for (int shift = 0; shift < 32; shift += 8)
	{
		const int32_t a = (int32_t)((actual >> shift) & 0xFFu);
		const int32_t b = (int32_t)((expected >> shift) & 0xFFu);
		if (abs(a - b) > tolerance)
		{
			return false;
		}
	}
	return true;
}

static bool decode_png_file(dd_test* t, dd_string path, test_surface* out)
{
	memset(out, 0, sizeof *out);
	uint8_t* bytes = NULL;
	size_t bytes_len = 0;
	dd_error err;
	memset(&err, 0, sizeof err);
	if (!DD_EXPECT_OK(t, fd_read_file(path, t->alloc, &bytes, &bytes_len, &err)))
	{
		return false;
	}
	png_image png;
	memset(&png, 0, sizeof png);
	png.version = PNG_IMAGE_VERSION;
	if (!DD_EXPECT(t, png_image_begin_read_from_memory(&png, bytes, bytes_len) != 0))
	{
		dd_free(t->alloc, bytes, bytes_len);
		return false;
	}
	png.format = PNG_FORMAT_RGBA;
	const size_t rgba_size = PNG_IMAGE_SIZE(png);
	uint8_t* rgba = (uint8_t*)dd_alloc(t->alloc, rgba_size);
	if (!DD_EXPECT(t, rgba != NULL))
	{
		png_image_free(&png);
		dd_free(t->alloc, bytes, bytes_len);
		return false;
	}
	const int ok = png_image_finish_read(&png, NULL, rgba, 0, NULL);
	dd_free(t->alloc, bytes, bytes_len);
	if (!DD_EXPECT(t, ok != 0))
	{
		dd_free(t->alloc, rgba, rgba_size);
		return false;
	}
	const bool made = make_surface(t, (int32_t)png.width, (int32_t)png.height, 0, out);
	if (made)
	{
		for (int32_t y = 0; y < (int32_t)png.height; ++y)
		{
			for (int32_t x = 0; x < (int32_t)png.width; ++x)
			{
				const uint8_t* p = rgba + ((size_t)y * (size_t)png.width + (size_t)x) * 4u;
				const uint32_t argb = ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) |
				                      (uint32_t)p[2];
				DD_EXPECT_OK(t, draw_surface_set_pixel(out->slice, x, y, argb));
			}
		}
	}
	dd_free(t->alloc, rgba, rgba_size);
	return made;
}

static bool write_surface_png(dd_test* t, const dd_image_slice* s, dd_string path)
{
	fd_image img;
	img.pixels = s->pixels;
	img.size = (size_t)s->stride * (size_t)s->height;
	img.width = s->width;
	img.height = s->height;
	img.stride = (size_t)s->stride;

	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	dd_memory_file mf;
	dd_memory_file_growable(&mf, &arena);
	const dd_file_writer writer = dd_memory_file_writer(&mf);
	dd_error err;
	memset(&err, 0, sizeof err);
	dd_status st = fd_encode_png(&img, t->alloc, &writer, &err);
	if (st == DD_OK)
	{
		st = fd_write_file_atomic(path, dd_memory_file_bytes(&mf), &err);
	}
	dd_arena_free(&arena);
	return DD_EXPECT_OK(t, st);
}

static void png_round_trip_preserves_pixels(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	test_surface s;
	if (!make_surface(t, 8, 4, 0xFF102030u, &s))
	{
		fd_test_temp_cleanup(&tmp);
		return;
	}
	DD_EXPECT_OK(t, draw_surface_set_pixel(s.slice, 0, 0, 0xFFFF0000u));
	DD_EXPECT_OK(t, draw_surface_set_pixel(s.slice, 2, 1, 0xFF00FF00u));
	DD_EXPECT_OK(t, draw_surface_set_pixel(s.slice, 7, 3, 0xFF0000FFu));

	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".png", path_buf);
	if (write_surface_png(t, &s.slice, path))
	{
		uint8_t* raw = NULL;
		size_t raw_len = 0;
		dd_error err;
		memset(&err, 0, sizeof err);
		if (DD_EXPECT_OK(t, fd_read_file(path, t->alloc, &raw, &raw_len, &err)))
		{
			DD_EXPECT(t, raw_len > 8);
			DD_EXPECT_EQ_U64(t, 0x89u, raw[0]);
			DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr("PNG")), dd_view_u8_make(raw + 1, 3));
			dd_free(t->alloc, raw, raw_len);
		}
		test_surface decoded;
		if (decode_png_file(t, path, &decoded))
		{
			DD_EXPECT_EQ_I64(t, 8, decoded.slice.width);
			DD_EXPECT_EQ_I64(t, 4, decoded.slice.height);
			DD_EXPECT_EQ_U64(t, 0xFFFF0000u, pixel_at(t, &decoded.slice, 0, 0));
			DD_EXPECT_EQ_U64(t, 0xFF00FF00u, pixel_at(t, &decoded.slice, 2, 1));
			DD_EXPECT_EQ_U64(t, 0xFF0000FFu, pixel_at(t, &decoded.slice, 7, 3));
			DD_EXPECT_EQ_U64(t, 0xFF102030u, pixel_at(t, &decoded.slice, 4, 2));
			free_surface(t->alloc, &decoded);
		}
	}
	free_surface(t->alloc, &s);
	fd_test_temp_cleanup(&tmp);
}

static void png_round_trip_preserves_alpha(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	test_surface s;
	if (!make_surface(t, 4, 1, 0x00000000u, &s))
	{
		fd_test_temp_cleanup(&tmp);
		return;
	}
	DD_EXPECT_OK(t, draw_surface_set_pixel(s.slice, 0, 0, 0x80FF8040u));

	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".png", path_buf);
	if (write_surface_png(t, &s.slice, path))
	{
		test_surface decoded;
		if (decode_png_file(t, path, &decoded))
		{
			DD_EXPECT_EQ_U64(t, 0x80FF8040u, pixel_at(t, &decoded.slice, 0, 0));
			DD_EXPECT_EQ_U64(t, 0x00000000u, pixel_at(t, &decoded.slice, 1, 0));
			free_surface(t->alloc, &decoded);
		}
	}
	free_surface(t->alloc, &s);
	fd_test_temp_cleanup(&tmp);
}

static void libfiles_png_boundary_accepts_surface_bgra(dd_test* t)
{
	test_surface s;
	if (!make_surface(t, 2, 1, 0xFF102030u, &s))
	{
		return;
	}
	DD_EXPECT_OK(t, draw_surface_set_pixel(s.slice, 0, 0, 0x80402010u));

	dd_image_view view = dd_image_slice_view(s.slice);
	view.orientation = DD_ORIENTATION_TOP_LEFT;
	DD_EXPECT_EQ_I64(t, 2, view.width);
	DD_EXPECT_EQ_I64(t, 1, view.height);
	DD_EXPECT(t, view.format == DD_PIXEL_BGRA8);
	DD_EXPECT_EQ_U64(t, DD_ORIENTATION_TOP_LEFT, view.orientation);

	dd_arena scratch;
	dd_arena out_arena;
	dd_arena_init_growable(&scratch, t->alloc, 64 * 1024);
	dd_arena_init_growable(&out_arena, t->alloc, 64 * 1024);
	dd_memory_file mf;
	dd_memory_file_growable(&mf, &out_arena);
	const dd_file_writer writer = dd_memory_file_writer(&mf);
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, lf_encode_png(&view, NULL, t->alloc, &scratch, &writer, NULL, &err));
	const dd_view_u8 data = dd_memory_file_bytes(&mf);
	DD_EXPECT(t, data.len > 8);
	if (data.len > 4)
	{
		DD_EXPECT_EQ_U64(t, 0x89u, data.p[0]);
		DD_EXPECT_EQ_U64(t, 'P', data.p[1]);
		DD_EXPECT_EQ_U64(t, 'N', data.p[2]);
		DD_EXPECT_EQ_U64(t, 'G', data.p[3]);
	}
	dd_arena_free(&scratch);
	dd_arena_free(&out_arena);
	free_surface(t->alloc, &s);
}

static void shared_pixel_surface_draw_context_writes_pixels(dd_test* t)
{
	test_surface s;
	if (!make_surface(t, 20, 20, 0xFF000000u, &s))
	{
		return;
	}
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 64 * 1024);
	draw_list list;
	memset(&list, 0, sizeof list);
	draw_recorder rec = draw_list_begin(&list, &arena);
	draw_list_fill_rect(&rec, (ld_rect){0, 0, 20, 20}, draw_color_rgba8(255, 255, 255, 255));
	DD_EXPECT_OK(t, draw_list_end(&rec));

	draw_frame frame;
	memset(&frame, 0, sizeof frame);
	frame.target = s.slice;
	frame.damage = (ld_rect){0, 0, 20, 20};
	frame.list = &list;
	frame.kernels = DRAW_KERNELS_BEST;
	draw_stats stats;
	memset(&stats, 0, sizeof stats);
	DD_EXPECT_OK(t, draw_raster(&frame, &arena, &stats));
	dd_arena_free(&arena);

	DD_EXPECT_EQ_U64(t, 0x00FFFFFFu, pixel_at(t, &s.slice, 10, 10) & 0x00FFFFFFu);
	free_surface(t->alloc, &s);
}

/* The pixels of image in area whose BGRA8 value, read as 0xAARRGGBB, is not argb. */
static uint64_t pixels_unlike(const fd_image* image, ld_rect area, uint32_t argb)
{
	uint64_t count = 0;
	for (int32_t y = area.top; y < area.bottom; ++y)
	{
		const uint8_t* row = image->pixels + (size_t)y * image->stride;
		for (int32_t x = area.left; x < area.right; ++x)
		{
			const uint8_t* p = row + (size_t)x * 4u;
			const uint32_t value = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
			                       ((uint32_t)p[3] << 24);
			count += value != argb ? 1u : 0u;
		}
	}
	return count;
}

static void an_exported_page_holds_the_drawing(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	fd_document* doc = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, doc != NULL))
	{
		fd_test_temp_cleanup(&tmp);
		return;
	}
	fd_document_set_paper(doc, fd_rgb(0xFF, 0xFF, 0xFF));

	fd_style solid = fd_style_default();
	solid.fill = fd_rgb(0xC0, 0x20, 0x20);
	solid.has_line = false;
	fd_object left = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){-500, 300, -100, -300}, solid);
	fd_object_set_text(&left, dd_string_cstr("label"));
	(void)fd_document_add(doc, &left);

	fd_style gradient = fd_style_default();
	gradient.fill = fd_rgb(0x00, 0x00, 0xFF);
	gradient.fill_end = fd_rgb(0x00, 0xFF, 0x00);
	gradient.gradient = true;
	gradient.has_line = false;
	const fd_object grad_obj = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){100, 300, 500, -300}, gradient);
	(void)fd_document_add(doc, &grad_obj);

	fd_style framed = fd_style_default();
	framed.has_fill = false;
	framed.line = fd_rgb(0x10, 0x10, 0x10);
	framed.line_width = 8;
	const fd_object frame_obj = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){-50, 50, 50, -50}, framed);
	(void)fd_document_add(doc, &frame_obj);

	fd_style line = fd_style_default();
	line.has_fill = false;
	line.line = fd_rgb(0x20, 0x40, 0x80);
	line.line_width = 4;
	const fd_object line_obj = fd_object_make(FD_SHAPE_LINE, (ld_rect){-500, -380, 500, -380}, line);
	(void)fd_document_add(doc, &line_obj);

	fd_image page;
	memset(&page, 0, sizeof page);
	dd_error err;
	memset(&err, 0, sizeof err);
	const ld_rect label_area = {150, 405, 350, 445};
	if (DD_EXPECT_OK(t, fd_render_document(doc, 100, NULL, t->alloc, &page, &err)))
	{
		DD_EXPECT_EQ_I64(t, 1100, page.width);
		DD_EXPECT_EQ_I64(t, 850, page.height);
		DD_EXPECT_EQ_U64(t, 0, pixels_unlike(&page, label_area, 0xFFC02020u));
		fd_image_free(t->alloc, &page);
	}
	/* With a text host, as an export and a print have, the label is set on the shape. */
	const draw_text_host host = draw_test_host();
	if (DD_EXPECT_OK(t, fd_render_document(doc, 100, &host, t->alloc, &page, &err)))
	{
		DD_EXPECT(t, pixels_unlike(&page, label_area, 0xFFC02020u) != 0);
		fd_image_free(t->alloc, &page);

		char path_buf[FD_TEST_PATH_MAX];
		const dd_string path = fd_test_temp_path(&tmp, ".png", path_buf);
		if (DD_EXPECT_OK(t, fd_export_png(doc, path, 100, &host, t->alloc, &err)))
		{
			test_surface decoded;
			if (decode_png_file(t, path, &decoded))
			{
				DD_EXPECT_EQ_U64(t, 0xFFFFFFFFu, pixel_at(t, &decoded.slice, 5, 5));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 250, 200), 0xFFC02020u, 1));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 850, 126), 0xFF0000FFu, 3));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 850, 425), 0xFF00807Fu, 3));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 850, 724), 0xFF00FF00u, 3));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 500, 425), 0xFF101010u, 1));
				DD_EXPECT_EQ_U64(t, 0xFFFFFFFFu, pixel_at(t, &decoded.slice, 550, 425));
				DD_EXPECT(t, near_argb(pixel_at(t, &decoded.slice, 300, 805), 0xFF204080u, 1));
				DD_EXPECT_EQ_U64(t, 0xFFFFFFFFu, pixel_at(t, &decoded.slice, 300, 809));
				free_surface(t->alloc, &decoded);
			}
		}
	}
	fd_document_destroy(doc);
	fd_test_temp_cleanup(&tmp);
}

static void exporting_nothing_fails(dd_test* t)
{
	fd_image empty;
	memset(&empty, 0, sizeof empty);
	dd_arena arena;
	dd_arena_init_growable(&arena, t->alloc, 4096);
	dd_memory_file mf;
	dd_memory_file_growable(&mf, &arena);
	const dd_file_writer writer = dd_memory_file_writer(&mf);
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_STATUS(t, DD_INVALID_ARGUMENT, fd_encode_png(&empty, t->alloc, &writer, &err));
	dd_arena_free(&arena);
}

static void exporting_to_an_unavailable_file_fails(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char missing_buf[FD_TEST_PATH_MAX + 64];
	const int n = snprintf(missing_buf, sizeof missing_buf, "%s/missing-directory/image.png", tmp.root);
	if (DD_EXPECT(t, n > 0 && (size_t)n < sizeof missing_buf))
	{
		fd_document* doc = fd_document_create(t->alloc);
		if (DD_EXPECT(t, doc != NULL))
		{
			dd_error err;
			memset(&err, 0, sizeof err);
			const dd_status st = fd_export_png(doc, dd_string_make((const uint8_t*)missing_buf, (size_t)n), 100, NULL,
			                                   t->alloc, &err);
			DD_EXPECT(t, st != DD_OK);
			fd_document_destroy(doc);
		}
	}
	fd_test_temp_cleanup(&tmp);
}

static void atomic_png_write_reports_shared_writer_failures(dd_test* t)
{
	static const sys_atomic_test_failure failures[] = {
		SYS_ATOMIC_TEST_OPEN,
		SYS_ATOMIC_TEST_WRITE,
		SYS_ATOMIC_TEST_FLUSH,
		SYS_ATOMIC_TEST_COMMIT,
	};
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	fd_document* doc = fd_document_create(t->alloc);
	if (DD_EXPECT(t, doc != NULL))
	{
		for (size_t i = 0; i < sizeof failures / sizeof failures[0]; ++i)
		{
			char path_buf[FD_TEST_PATH_MAX];
			const dd_string path = fd_test_temp_path(&tmp, ".png", path_buf);
			dd_error err;
			memset(&err, 0, sizeof err);
			sys_test_set_atomic_file_failure(failures[i]);
			const dd_status st = fd_export_png(doc, path, 100, NULL, t->alloc, &err);
			sys_test_set_atomic_file_failure(SYS_ATOMIC_TEST_NONE);
			DD_EXPECT(t, st != DD_OK);
		}
		fd_document_destroy(doc);
	}
	fd_test_temp_cleanup(&tmp);
}

static const dd_test_case png_cases[] = {
	{"png_round_trip_preserves_pixels", png_round_trip_preserves_pixels},
	{"png_round_trip_preserves_alpha", png_round_trip_preserves_alpha},
	{"libfiles_png_boundary_accepts_surface_bgra", libfiles_png_boundary_accepts_surface_bgra},
	{"shared_pixel_surface_draw_context_writes_pixels", shared_pixel_surface_draw_context_writes_pixels},
	{"an_exported_page_holds_the_drawing", an_exported_page_holds_the_drawing},
	{"exporting_nothing_fails", exporting_nothing_fails},
	{"exporting_to_an_unavailable_file_fails", exporting_to_an_unavailable_file_fails},
	{"atomic_png_write_reports_shared_writer_failures", atomic_png_write_reports_shared_writer_failures},
};

const dd_test_suite fd_png_suite = {
	"png",
	png_cases,
	sizeof png_cases / sizeof png_cases[0],
};
