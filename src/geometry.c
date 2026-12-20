/* Rectangles, the document-to-device transform, and the UTF-8 a label is edited in. */

#include "fd.h"

#include <math.h>
#include <string.h>

ld_rect fd_rect_normalized(ld_rect r)
{
	ld_rect n = r;
	if (n.left > n.right)
	{
		n.left = r.right;
		n.right = r.left;
	}
	if (n.top > n.bottom)
	{
		n.top = r.bottom;
		n.bottom = r.top;
	}
	return n;
}

ld_rect fd_rect_inflate(ld_rect r, int32_t dx, int32_t dy)
{
	ld_rect n = {r.left - dx, r.top - dy, r.right + dx, r.bottom + dy};
	return n;
}

ld_rect fd_rect_offset(ld_rect r, int32_t dx, int32_t dy)
{
	ld_rect n = {r.left + dx, r.top + dy, r.right + dx, r.bottom + dy};
	return n;
}

bool fd_rect_equal(ld_rect a, ld_rect b)
{
	return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

fd_rectf fd_rectf_around(ld_pointf a, ld_pointf b)
{
	fd_rectf r = {fminf(a.x, b.x), fminf(a.y, b.y), fmaxf(a.x, b.x), fmaxf(a.y, b.y)};
	return r;
}

fd_rectf fd_rectf_from_rect(ld_rect r)
{
	fd_rectf f = {(float)r.left, (float)r.top, (float)r.right, (float)r.bottom};
	return f;
}

ld_rect fd_rectf_to_rect(fd_rectf r)
{
	ld_rect n = {(int32_t)floorf(r.left), (int32_t)floorf(r.top), (int32_t)ceilf(r.right), (int32_t)ceilf(r.bottom)};
	return n;
}

fd_rectf fd_rectf_inflate(fd_rectf r, float amount)
{
	fd_rectf n = {r.left - amount, r.top - amount, r.right + amount, r.bottom + amount};
	return n;
}

ld_pointf fd_to_device(fd_transform t, ld_point p)
{
	ld_pointf d = {(float)p.x * t.scale + t.offset_x, t.offset_y - (float)p.y * t.scale};
	return d;
}

ld_point fd_to_doc(fd_transform t, ld_pointf p)
{
	ld_point d = {(int32_t)((p.x - t.offset_x) / t.scale), (int32_t)((t.offset_y - p.y) / t.scale)};
	return d;
}

float fd_to_device_length(fd_transform t, int32_t length)
{
	return (float)length * t.scale;
}

fd_rectf fd_to_device_rect(fd_transform t, ld_rect r)
{
	ld_point a = {r.left, r.top};
	ld_point b = {r.right, r.bottom};
	return fd_rectf_around(fd_to_device(t, a), fd_to_device(t, b));
}

/* ---- UTF-8 ---------------------------------------------------------------------------------------------------- */

static bool is_continuation(uint8_t byte)
{
	return (byte & 0xC0u) == 0x80u;
}

uint32_t fd_utf8_previous(dd_string text, uint32_t at)
{
	if (at > text.len)
	{
		at = (uint32_t)text.len;
	}
	if (at == 0)
	{
		return 0;
	}
	uint32_t i = at - 1;
	while (i > 0 && is_continuation(text.p[i]))
	{
		--i;
	}
	return i;
}

uint32_t fd_utf8_next(dd_string text, uint32_t at)
{
	if (at >= text.len)
	{
		return (uint32_t)text.len;
	}
	uint32_t i = at + 1;
	while (i < text.len && is_continuation(text.p[i]))
	{
		++i;
	}
	return i;
}

size_t fd_utf8_fit(dd_string text, size_t cap)
{
	if (text.len <= cap)
	{
		return text.len;
	}
	size_t n = cap;
	while (n > 0 && is_continuation(text.p[n]))
	{
		--n;
	}
	return n;
}

uint32_t fd_utf8_encode(uint32_t c, uint8_t out[4])
{
	if (c < 0x80u)
	{
		out[0] = (uint8_t)c;
		return 1;
	}
	if (c < 0x800u)
	{
		out[0] = (uint8_t)(0xC0u | (c >> 6));
		out[1] = (uint8_t)(0x80u | (c & 0x3Fu));
		return 2;
	}
	if (c >= 0xD800u && c <= 0xDFFFu)
	{
		return 0;
	}
	if (c < 0x10000u)
	{
		out[0] = (uint8_t)(0xE0u | (c >> 12));
		out[1] = (uint8_t)(0x80u | ((c >> 6) & 0x3Fu));
		out[2] = (uint8_t)(0x80u | (c & 0x3Fu));
		return 3;
	}
	if (c <= 0x10FFFFu)
	{
		out[0] = (uint8_t)(0xF0u | (c >> 18));
		out[1] = (uint8_t)(0x80u | ((c >> 12) & 0x3Fu));
		out[2] = (uint8_t)(0x80u | ((c >> 6) & 0x3Fu));
		out[3] = (uint8_t)(0x80u | (c & 0x3Fu));
		return 4;
	}
	return 0;
}

uint32_t fd_utf8_decode(dd_string text, size_t* at)
{
	const size_t i = *at;
	const uint8_t b0 = text.p[i];
	uint32_t length = 0;
	uint32_t c = 0;
	uint32_t min = 0;
	if (b0 < 0x80u)
	{
		*at = i + 1;
		return b0;
	}
	if ((b0 & 0xE0u) == 0xC0u)
	{
		length = 2;
		c = b0 & 0x1Fu;
		min = 0x80u;
	}
	else if ((b0 & 0xF0u) == 0xE0u)
	{
		length = 3;
		c = b0 & 0x0Fu;
		min = 0x800u;
	}
	else if ((b0 & 0xF8u) == 0xF0u)
	{
		length = 4;
		c = b0 & 0x07u;
		min = 0x10000u;
	}
	else
	{
		*at = i + 1;
		return 0xFFFDu;
	}
	if (i + length > text.len)
	{
		*at = i + 1;
		return 0xFFFDu;
	}
	for (uint32_t k = 1; k < length; ++k)
	{
		const uint8_t b = text.p[i + k];
		if (!is_continuation(b))
		{
			*at = i + 1;
			return 0xFFFDu;
		}
		c = (c << 6) | (b & 0x3Fu);
	}
	if (c < min || c > 0x10FFFFu || (c >= 0xD800u && c <= 0xDFFFu))
	{
		*at = i + 1;
		return 0xFFFDu;
	}
	*at = i + length;
	return c;
}

static uint8_t lower_ascii(uint8_t c)
{
	return c >= 'A' && c <= 'Z' ? (uint8_t)(c + ('a' - 'A')) : c;
}

bool fd_string_equal_nocase(dd_string a, dd_string b)
{
	if (a.len != b.len)
	{
		return false;
	}
	for (size_t i = 0; i < a.len; ++i)
	{
		if (lower_ascii(a.p[i]) != lower_ascii(b.p[i]))
		{
			return false;
		}
	}
	return true;
}
