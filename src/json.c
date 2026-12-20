/* The bytes fast-draw writes, its pretty JSON writer, and reading through text's JSON tree with the fallbacks a
   hand-edited, truncated or older document needs: each value's kind is checked, and a missing or mistyped one falls
   back, so such a document still loads. */

#include "fd.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

void fd_text_init(fd_text* t, const dd_allocator* alloc)
{
	t->alloc = alloc;
	t->p = NULL;
	t->len = 0;
	t->cap = 0;
	t->failed = false;
}

void fd_text_free(fd_text* t)
{
	if (t->p != NULL)
	{
		dd_free(t->alloc, t->p, t->cap);
	}
	t->p = NULL;
	t->len = 0;
	t->cap = 0;
}

void fd_text_add(fd_text* t, dd_string s)
{
	if (t->failed || s.len == 0)
	{
		return;
	}
	if (t->len + s.len > t->cap)
	{
		size_t cap = t->cap < 256 ? 256 : t->cap;
		while (cap < t->len + s.len)
		{
			cap *= 2;
		}
		uint8_t* p = (uint8_t*)dd_alloc(t->alloc, cap);
		if (p == NULL)
		{
			t->failed = true;
			return;
		}
		if (t->len != 0)
		{
			memcpy(p, t->p, t->len);
		}
		if (t->p != NULL)
		{
			dd_free(t->alloc, t->p, t->cap);
		}
		t->p = p;
		t->cap = cap;
	}
	memcpy(t->p + t->len, s.p, s.len);
	t->len += s.len;
}

void fd_text_add_cstr(fd_text* t, const char* s)
{
	fd_text_add(t, dd_string_cstr(s));
}

/* ---- Writing -------------------------------------------------------------------------------------------------- */

void fd_json_out_init(fd_json_out* w, fd_text* text)
{
	w->text = text;
	w->depth = 0;
	w->after_key = false;
	for (int i = 0; i < FD_JSON_DEPTH; ++i)
	{
		w->empty[i] = true;
	}
}

static void indent(fd_json_out* w)
{
	fd_text_add_cstr(w->text, "\n");
	for (int32_t i = 0; i < w->depth; ++i)
	{
		fd_text_add_cstr(w->text, "  ");
	}
}

/* Before a value or a key: a comma after the one before, and a new line indented, unless it follows its key. */
static void prefix(fd_json_out* w)
{
	if (w->after_key)
	{
		w->after_key = false;
		return;
	}
	if (w->depth == 0)
	{
		return;
	}
	if (!w->empty[w->depth - 1])
	{
		fd_text_add_cstr(w->text, ",");
	}
	w->empty[w->depth - 1] = false;
	indent(w);
}

static void open_level(fd_json_out* w, const char* bracket)
{
	prefix(w);
	fd_text_add_cstr(w->text, bracket);
	if (w->depth < FD_JSON_DEPTH)
	{
		w->empty[w->depth] = true;
	}
	w->depth++;
}

static void close_level(fd_json_out* w, const char* bracket)
{
	if (w->depth == 0)
	{
		return;
	}
	const bool was_empty = w->depth > FD_JSON_DEPTH || w->empty[w->depth - 1];
	w->depth--;
	if (!was_empty)
	{
		indent(w);
	}
	fd_text_add_cstr(w->text, bracket);
	if (w->depth == 0)
	{
		fd_text_add_cstr(w->text, "\n");
	}
}

void fd_json_object(fd_json_out* w)
{
	open_level(w, "{");
}

void fd_json_end_object(fd_json_out* w)
{
	close_level(w, "}");
}

void fd_json_array(fd_json_out* w)
{
	open_level(w, "[");
}

void fd_json_end_array(fd_json_out* w)
{
	close_level(w, "]");
}

static void quoted(fd_text* t, dd_string s)
{
	static const char hex[] = "0123456789ABCDEF";
	fd_text_add_cstr(t, "\"");
	size_t run = 0;
	for (size_t i = 0; i < s.len; ++i)
	{
		const uint8_t c = s.p[i];
		const char* escape = NULL;
		char unicode[7];
		switch (c)
		{
		case '"': escape = "\\\""; break;
		case '\\': escape = "\\\\"; break;
		case '\b': escape = "\\b"; break;
		case '\f': escape = "\\f"; break;
		case '\n': escape = "\\n"; break;
		case '\r': escape = "\\r"; break;
		case '\t': escape = "\\t"; break;
		default:
			if (c < 0x20u)
			{
				unicode[0] = '\\';
				unicode[1] = 'u';
				unicode[2] = '0';
				unicode[3] = '0';
				unicode[4] = hex[c >> 4];
				unicode[5] = hex[c & 0xFu];
				unicode[6] = 0;
				escape = unicode;
			}
			break;
		}
		if (escape != NULL)
		{
			fd_text_add(t, dd_string_make(s.p + i - run, run));
			run = 0;
			fd_text_add_cstr(t, escape);
		}
		else
		{
			run++;
		}
	}
	fd_text_add(t, dd_string_make(s.p + s.len - run, run));
	fd_text_add_cstr(t, "\"");
}

void fd_json_key(fd_json_out* w, const char* key)
{
	prefix(w);
	quoted(w->text, dd_string_cstr(key));
	fd_text_add_cstr(w->text, ": ");
	w->after_key = true;
}

void fd_json_string(fd_json_out* w, dd_string value)
{
	prefix(w);
	quoted(w->text, value);
}

void fd_json_int(fd_json_out* w, int64_t value)
{
	char digits[24];
	(void)snprintf(digits, sizeof digits, "%" PRId64, value);
	prefix(w);
	fd_text_add_cstr(w->text, digits);
}

void fd_json_bool(fd_json_out* w, bool value)
{
	prefix(w);
	fd_text_add_cstr(w->text, value ? "true" : "false");
}

/* ---- Reading -------------------------------------------------------------------------------------------------- */

dd_status fd_json_parse(dd_string text, const dd_allocator* alloc, fd_json_doc* out, dd_error* error)
{
	if (text.len >= 3 && text.p[0] == 0xEFu && text.p[1] == 0xBBu && text.p[2] == 0xBFu)
	{
		text.p += 3;
		text.len -= 3;
	}
	dd_arena scratch;
	dd_arena_init_growable(&scratch, alloc, 64 * 1024);
	dd_pack pack = dd_pack_alloc(alloc);
	const txt_json* doc = NULL;
	const dd_status status = txt_json_parse(text, &scratch, &pack, &doc, error);
	dd_arena_free(&scratch);
	if (status != DD_OK)
	{
		return status;
	}
	out->doc = doc;
	out->alloc = alloc;
	return DD_OK;
}

void fd_json_free(fd_json_doc* doc)
{
	if (doc->doc != NULL)
	{
		dd_block_free(&doc->doc->block, doc->alloc);
	}
	doc->doc = NULL;
}

txt_json_node fd_json_member(const txt_json* doc, txt_json_node object, const char* name)
{
	if (object == TXT_JSON_NONE || txt_json_kind_of(doc, object) != TXT_JSON_OBJECT)
	{
		return TXT_JSON_NONE;
	}
	return txt_json_find(doc, object, dd_string_cstr(name));
}

bool fd_json_get_bool(const txt_json* doc, txt_json_node object, const char* name, bool fallback)
{
	const txt_json_node v = fd_json_member(doc, object, name);
	if (v == TXT_JSON_NONE)
	{
		return fallback;
	}
	const txt_json_kind kind = txt_json_kind_of(doc, v);
	if (kind == TXT_JSON_TRUE)
	{
		return true;
	}
	if (kind == TXT_JSON_FALSE)
	{
		return false;
	}
	return fallback;
}

int32_t fd_json_get_int(const txt_json* doc, txt_json_node object, const char* name, int32_t fallback)
{
	const txt_json_node v = fd_json_member(doc, object, name);
	if (v == TXT_JSON_NONE || txt_json_kind_of(doc, v) != TXT_JSON_NUMBER)
	{
		return fallback;
	}
	const double rounded = round(txt_json_get_double(doc, v));
	if (isnan(rounded))
	{
		return fallback;
	}
	if (rounded <= (double)INT32_MIN)
	{
		return INT32_MIN;
	}
	if (rounded >= (double)INT32_MAX)
	{
		return INT32_MAX;
	}
	return (int32_t)rounded;
}

dd_string fd_json_get_string(const txt_json* doc, txt_json_node object, const char* name)
{
	const txt_json_node v = fd_json_member(doc, object, name);
	if (v == TXT_JSON_NONE || txt_json_kind_of(doc, v) != TXT_JSON_STRING)
	{
		return dd_string_make(NULL, 0);
	}
	return txt_json_string(doc, v);
}
