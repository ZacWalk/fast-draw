/* Printing where there is no printer dialog: Linux and macOS. */

#include "fd.h"

bool fd_print_available(void)
{
	return false;
}

dd_status fd_print_document(const fd_document* d, dd_string title, const dd_allocator* alloc, dd_error* error)
{
	(void)d;
	(void)title;
	(void)alloc;
	/* Printing an image needs a system print dialog and spooler, which libdesktop does not offer here. */
	return dd_fail(error, DD_UNSUPPORTED, dd_string_cstr("printing is not available on this system"));
}
