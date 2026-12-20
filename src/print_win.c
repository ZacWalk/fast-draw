/* Printing through Windows' printer dialog and GDI: the page rastered at 200 dpi, fitted and centred. */

#include "fd.h"

#include "libdesktop/platform/agent.h"
#include "libdesktop/text/utf.h"

#include <windows.h>

#include <commdlg.h>

#include <string.h>

enum
{
	PRINT_DPI = 200,
	TITLE_UNITS = 512
};

bool fd_print_available(void)
{
	return true;
}

static void free_dialog(PRINTDLGW* dialog)
{
	if (dialog->hDC != NULL)
	{
		DeleteDC(dialog->hDC);
	}
	if (dialog->hDevMode != NULL)
	{
		GlobalFree(dialog->hDevMode);
	}
	if (dialog->hDevNames != NULL)
	{
		GlobalFree(dialog->hDevNames);
	}
}

dd_status fd_print_document(const fd_document* d, dd_string title, const dd_allocator* alloc, dd_error* error)
{
	/* The printer dialog would open on the user's desktop, beyond an agent's session, with nobody to answer it: it is
	   skipped as libdesktop skips its own pickers. */
	if (pf_agent_active())
	{
		return dd_fail(error, DD_REFUSED,
		               dd_string_cstr("Not shown, as nobody is there to answer it: the print dialog"));
	}

	PRINTDLGW dialog;
	memset(&dialog, 0, sizeof dialog);
	dialog.lStructSize = sizeof dialog;
	dialog.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS;
	dialog.nCopies = 1;
	if (!PrintDlgW(&dialog) || dialog.hDC == NULL)
	{
		free_dialog(&dialog);
		return DD_CANCELLED;
	}

	wchar_t name[TITLE_UNITS];
	size_t units = 0;
	const dd_string fitted = {title.p, fd_utf8_fit(title, TITLE_UNITS / 2 - 1)};
	dd_slice_u16 out = {(uint16_t*)name, TITLE_UNITS - 1};
	if (txt_utf8_to_utf16(fitted, out, &units) != DD_OK)
	{
		units = 0;
	}
	name[units] = 0;
	DOCINFOW info;
	memset(&info, 0, sizeof info);
	info.cbSize = sizeof info;
	info.lpszDocName = name;

	fd_image page;
	memset(&page, 0, sizeof page);
	dd_status status = fd_render_document(d, PRINT_DPI, alloc, &page, error);
	if (status != DD_OK)
	{
		free_dialog(&dialog);
		return status;
	}

	const int32_t printer_width = GetDeviceCaps(dialog.hDC, HORZRES);
	const int32_t printer_height = GetDeviceCaps(dialog.hDC, VERTRES);
	const double sx = (double)printer_width / (double)page.width;
	const double sy = (double)printer_height / (double)page.height;
	const double scale = sx < sy ? sx : sy;
	const int32_t width = (int32_t)((double)page.width * scale);
	const int32_t height = (int32_t)((double)page.height * scale);

	/* The rows may be padded, so the bitmap is as wide as a row and only the page's own columns are copied. */
	BITMAPINFO bitmap;
	memset(&bitmap, 0, sizeof bitmap);
	bitmap.bmiHeader.biSize = sizeof bitmap.bmiHeader;
	bitmap.bmiHeader.biWidth = (LONG)(page.stride / 4);
	bitmap.bmiHeader.biHeight = -page.height;
	bitmap.bmiHeader.biPlanes = 1;
	bitmap.bmiHeader.biBitCount = 32;
	bitmap.bmiHeader.biCompression = BI_RGB;

	bool ok = false;
	if (StartDocW(dialog.hDC, &info) > 0)
	{
		if (StartPage(dialog.hDC) > 0)
		{
			SetStretchBltMode(dialog.hDC, HALFTONE);
			StretchDIBits(dialog.hDC, (printer_width - width) / 2, (printer_height - height) / 2, width, height, 0, 0,
			              page.width, page.height, page.pixels, &bitmap, DIB_RGB_COLORS, SRCCOPY);
			ok = EndPage(dialog.hDC) > 0;
		}
		ok = EndDoc(dialog.hDC) > 0 && ok;
	}
	fd_image_free(alloc, &page);
	free_dialog(&dialog);
	if (!ok)
	{
		return dd_fail(error, DD_IO, dd_string_cstr("the printer did not take the page"));
	}
	return DD_OK;
}
