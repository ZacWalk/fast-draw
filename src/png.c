/* The page as a PNG, through libfiles. */

#include "fd.h"

#include <libfiles/encode.h>

#include <string.h>

dd_status fd_encode_png(const fd_image* image, const dd_allocator* alloc, const dd_file_writer* out, dd_error* error)
{
	if (image->pixels == NULL || image->width <= 0 || image->height <= 0)
	{
		return dd_fail(error, DD_INVALID_ARGUMENT, dd_string_cstr("there is nothing to save"));
	}
	dd_image_view view;
	memset(&view, 0, sizeof view);
	view.pixels = image->pixels;
	view.stride = (ptrdiff_t)image->stride;
	view.width = image->width;
	view.height = image->height;
	view.format = DD_PIXEL_BGRA8;
	view.orientation = DD_ORIENTATION_TOP_LEFT;
	dd_arena scratch;
	dd_arena_init_growable(&scratch, alloc, 64 * 1024);
	const dd_status status = lf_encode_png(&view, NULL, alloc, &scratch, out, NULL, error);
	dd_arena_free(&scratch);
	return status;
}

dd_status fd_export_png(const fd_document* d, dd_string path, int32_t dpi, const draw_text_host* text,
                        const dd_allocator* alloc, dd_error* error)
{
	fd_image image;
	memset(&image, 0, sizeof image);
	dd_status status = fd_render_document(d, dpi, text, alloc, &image, error);
	if (status != DD_OK)
	{
		return status;
	}
	dd_arena arena;
	dd_arena_init_growable(&arena, alloc, 256 * 1024);
	dd_memory_file memory;
	dd_memory_file_growable(&memory, &arena);
	const dd_file_writer writer = dd_memory_file_writer(&memory);
	status = fd_encode_png(&image, alloc, &writer, error);
	fd_image_free(alloc, &image);
	if (status == DD_OK)
	{
		const dd_view_u8 bytes = dd_memory_file_bytes(&memory);
		if (bytes.len == 0)
		{
			status = dd_fail(error, DD_MALFORMED, dd_string_cstr("PNG encoder returned no data"));
		}
		else
		{
			status = fd_write_file_atomic(path, bytes, error);
		}
	}
	dd_arena_free(&arena);
	return status;
}
