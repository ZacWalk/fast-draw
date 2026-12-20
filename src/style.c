/* Styles: their defaults, the delta a sidebar control pushes, hex colours, and their JSON. */

#include "fd.h"

#include <stdio.h>
#include <string.h>

static const dd_string gradient_names[2] = {DD_STR("down"), DD_STR("right")};

fd_style fd_style_default(void)
{
	fd_style s = {
		.has_fill = true,
		.gradient = false,
		.has_line = true,
		.start_arrow = false,
		.end_arrow = false,
		.direction = FD_GRADIENT_DOWN,
		.fill = 0xDCE9FBu,
		.fill_end = 0x8FB8E8u,
		.line = 0x1F4B7Au,
		.line_width = 2,
		.text_colour = 0x1B1B1Fu,
		.font_size = 11,
	};
	return s;
}

bool fd_style_equal(const fd_style* a, const fd_style* b)
{
	return a->has_fill == b->has_fill && a->gradient == b->gradient && a->has_line == b->has_line &&
	       a->start_arrow == b->start_arrow && a->end_arrow == b->end_arrow && a->direction == b->direction &&
	       a->fill == b->fill && a->fill_end == b->fill_end && a->line == b->line && a->line_width == b->line_width &&
	       a->text_colour == b->text_colour && a->font_size == b->font_size;
}

void fd_style_apply_delta(const fd_style* before, const fd_style* after, fd_style* target)
{
	if (before->has_fill != after->has_fill)
	{
		target->has_fill = after->has_fill;
	}
	if (before->fill != after->fill)
	{
		target->fill = after->fill;
	}
	if (before->gradient != after->gradient)
	{
		target->gradient = after->gradient;
	}
	if (before->fill_end != after->fill_end)
	{
		target->fill_end = after->fill_end;
	}
	if (before->direction != after->direction)
	{
		target->direction = after->direction;
	}
	if (before->has_line != after->has_line)
	{
		target->has_line = after->has_line;
	}
	if (before->line != after->line)
	{
		target->line = after->line;
	}
	if (before->line_width != after->line_width)
	{
		target->line_width = after->line_width;
	}
	if (before->start_arrow != after->start_arrow)
	{
		target->start_arrow = after->start_arrow;
	}
	if (before->end_arrow != after->end_arrow)
	{
		target->end_arrow = after->end_arrow;
	}
	if (before->text_colour != after->text_colour)
	{
		target->text_colour = after->text_colour;
	}
	if (before->font_size != after->font_size)
	{
		target->font_size = after->font_size;
	}
}

void fd_colour_to_hex(fd_colour colour, char out[8])
{
	(void)snprintf(out, 8, "#%02x%02x%02x", (int)(colour >> 16 & 0xFFu), (int)(colour >> 8 & 0xFFu),
	               (int)(colour & 0xFFu));
}

fd_colour fd_colour_from_hex(dd_string text, fd_colour fallback)
{
	if (text.len != 7 || text.p[0] != '#')
	{
		return fallback;
	}
	uint32_t value = 0;
	for (size_t i = 1; i < 7; ++i)
	{
		const uint8_t c = text.p[i];
		uint32_t digit = 0;
		if (c >= '0' && c <= '9')
		{
			digit = (uint32_t)(c - '0');
		}
		else if (c >= 'a' && c <= 'f')
		{
			digit = (uint32_t)(c - 'a' + 10);
		}
		else if (c >= 'A' && c <= 'F')
		{
			digit = (uint32_t)(c - 'A' + 10);
		}
		else
		{
			return fallback;
		}
		value = value << 4 | digit;
	}
	return value;
}

static void write_colour(fd_json_out* w, const char* key, fd_colour colour)
{
	char hex[8];
	fd_colour_to_hex(colour, hex);
	fd_json_key(w, key);
	fd_json_string(w, dd_string_cstr(hex));
}

static void write_bool(fd_json_out* w, const char* key, bool value)
{
	fd_json_key(w, key);
	fd_json_bool(w, value);
}

void fd_style_to_json(const fd_style* style, fd_json_out* w)
{
	fd_json_object(w);

	fd_json_key(w, "fill");
	fd_json_object(w);
	write_bool(w, "visible", style->has_fill);
	write_colour(w, "colour", style->fill);
	write_bool(w, "gradient", style->gradient);
	write_colour(w, "endColour", style->fill_end);
	fd_json_key(w, "direction");
	fd_json_string(w, gradient_names[style->direction == FD_GRADIENT_RIGHT ? 1 : 0]);
	fd_json_end_object(w);

	fd_json_key(w, "line");
	fd_json_object(w);
	write_bool(w, "visible", style->has_line);
	write_colour(w, "colour", style->line);
	fd_json_key(w, "width");
	fd_json_int(w, style->line_width);
	write_bool(w, "startArrow", style->start_arrow);
	write_bool(w, "endArrow", style->end_arrow);
	fd_json_end_object(w);

	fd_json_key(w, "text");
	fd_json_object(w);
	write_colour(w, "colour", style->text_colour);
	fd_json_key(w, "size");
	fd_json_int(w, style->font_size);
	fd_json_end_object(w);

	fd_json_end_object(w);
}

static int32_t clamp_i32(int32_t v, int32_t lo, int32_t hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

/* A member that is an object, or none. */
static txt_json_node object_member(const txt_json* doc, txt_json_node node, const char* name)
{
	const txt_json_node found = fd_json_member(doc, node, name);
	return found != TXT_JSON_NONE && txt_json_kind_of(doc, found) == TXT_JSON_OBJECT ? found : TXT_JSON_NONE;
}

fd_style fd_style_from_json(const txt_json* doc, txt_json_node node, const fd_style* fallback)
{
	fd_style style = *fallback;

	const txt_json_node fill = object_member(doc, node, "fill");
	style.has_fill = fd_json_get_bool(doc, fill, "visible", style.has_fill);
	style.fill = fd_colour_from_hex(fd_json_get_string(doc, fill, "colour"), style.fill);
	style.gradient = fd_json_get_bool(doc, fill, "gradient", style.gradient);
	style.fill_end = fd_colour_from_hex(fd_json_get_string(doc, fill, "endColour"), style.fill_end);
	const dd_string direction = fd_json_get_string(doc, fill, "direction");
	for (uint32_t i = 0; i < 2; ++i)
	{
		if (direction.len == gradient_names[i].len && memcmp(direction.p, gradient_names[i].p, direction.len) == 0)
		{
			style.direction = i == 0 ? FD_GRADIENT_DOWN : FD_GRADIENT_RIGHT;
		}
	}

	const txt_json_node line = object_member(doc, node, "line");
	style.has_line = fd_json_get_bool(doc, line, "visible", style.has_line);
	style.line = fd_colour_from_hex(fd_json_get_string(doc, line, "colour"), style.line);
	style.line_width = clamp_i32(fd_json_get_int(doc, line, "width", style.line_width), 0, FD_LINE_WIDTH_MAX);
	style.start_arrow = fd_json_get_bool(doc, line, "startArrow", style.start_arrow);
	style.end_arrow = fd_json_get_bool(doc, line, "endArrow", style.end_arrow);

	const txt_json_node text = object_member(doc, node, "text");
	style.text_colour = fd_colour_from_hex(fd_json_get_string(doc, text, "colour"), style.text_colour);
	style.font_size = clamp_i32(fd_json_get_int(doc, text, "size", style.font_size), 4, 200);

	return style;
}
