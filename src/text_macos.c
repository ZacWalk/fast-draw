/* The system's text engine for a page drawn away from the window: Core Text. */

#include "fd.h"

#include "libdesktop/draw/text_coretext.h"

dd_status fd_text_host_create(const dd_allocator* alloc, draw_text_host* out, dd_error* error)
{
	const dd_status status = draw_coretext_host_create(alloc, out);
	if (status != DD_OK)
	{
		return dd_fail(error, status, dd_string_cstr("Core Text could not be started to set the labels"));
	}
	return DD_OK;
}

void fd_text_host_destroy(draw_text_host* host, const dd_allocator* alloc)
{
	draw_coretext_host_destroy(host, alloc);
}
