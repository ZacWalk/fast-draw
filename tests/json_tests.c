#include "dd_test.h"
#include "fd.h"
#include "fd_test_temp.h"

#include <limits.h>
#include <string.h>

static void parsing_skips_a_byte_order_mark(dd_test* t)
{
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, fd_json_parse(dd_string_cstr("\xEF\xBB\xBF{\"a\":1}"), t->alloc, &doc, &err));
	if (doc.doc != NULL)
	{
		DD_EXPECT_EQ_I64(t, 1, fd_json_get_int(doc.doc, txt_json_root(doc.doc), "a", 0));
		fd_json_free(&doc);
	}
}

static void malformed_json_fails(dd_test* t)
{
	static const char* const inputs[] = {"", "[1,2", "{\"a\" 1}", "1 2"};
	for (size_t i = 0; i < sizeof inputs / sizeof inputs[0]; ++i)
	{
		fd_json_doc doc;
		dd_error err;
		memset(&doc, 0, sizeof doc);
		memset(&err, 0, sizeof err);
		const dd_status status = fd_json_parse(dd_string_cstr(inputs[i]), t->alloc, &doc, &err);
		DD_EXPECT(t, status != DD_OK);
		if (status == DD_OK)
		{
			fd_json_free(&doc);
		}
	}
}

static void deep_nesting_is_refused(dd_test* t)
{
	/* Hostile input nested past TXT_JSON_MAX_DEPTH is refused with DD_LIMIT rather than exhausting the stack. */
	const size_t depth = 100000;
	uint8_t* buf = (uint8_t*)dd_alloc(t->alloc, depth * 2);
	if (!DD_EXPECT(t, buf != NULL))
	{
		return;
	}
	memset(buf, '[', depth);
	memset(buf + depth, ']', depth);
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	const dd_status status = fd_json_parse(dd_string_make(buf, depth * 2), t->alloc, &doc, &err);
	DD_EXPECT_STATUS(t, DD_LIMIT, status);
	if (status == DD_OK)
	{
		fd_json_free(&doc);
	}
	dd_free(t->alloc, buf, depth * 2);
}

static void readers_fall_back_on_missing_or_mistyped_members(dd_test* t)
{
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t,
	             fd_json_parse(dd_string_cstr("{\"flag\":true,\"count\":7,\"text\":\"x\",\"half\":2.5,\"huge\":1e30}"),
	                           t->alloc, &doc, &err));
	if (doc.doc == NULL)
	{
		return;
	}
	const txt_json_node root = txt_json_root(doc.doc);
	DD_EXPECT(t, fd_json_get_bool(doc.doc, root, "flag", false) == true);
	DD_EXPECT(t, fd_json_get_bool(doc.doc, root, "count", false) == false);
	DD_EXPECT(t, fd_json_get_bool(doc.doc, root, "missing", true) == true);
	DD_EXPECT_EQ_I64(t, 7, fd_json_get_int(doc.doc, root, "count", 0));
	DD_EXPECT_EQ_I64(t, 9, fd_json_get_int(doc.doc, root, "text", 9));
	DD_EXPECT_EQ_I64(t, 3, fd_json_get_int(doc.doc, root, "half", 0));
	DD_EXPECT_EQ_I64(t, INT32_MAX, fd_json_get_int(doc.doc, root, "huge", 0));
	DD_EXPECT(t, fd_json_member(doc.doc, root, "missing") == TXT_JSON_NONE);
	DD_EXPECT(t, fd_json_member(doc.doc, fd_json_member(doc.doc, root, "count"), "nested") == TXT_JSON_NONE);
	fd_json_free(&doc);
}

static void a_saved_document_keeps_its_layout(dd_test* t)
{
	/* The members in the order the format has always had them, indented by two spaces. */
	// clang-format off
	static const char expected[] =
		"{\n"
		"  \"format\": \"fast-draw\",\n"
		"  \"version\": 2,\n"
		"  \"units\": \"0.01in, origin at page centre, y up\",\n"
		"  \"page\": {\n"
		"    \"width\": 1100,\n"
		"    \"height\": 850\n"
		"  },\n"
		"  \"paperColour\": \"#ffffff\",\n"
		"  \"objects\": [\n"
		"    {\n"
		"      \"shape\": \"rectangle\",\n"
		"      \"position\": {\n"
		"        \"left\": -50,\n"
		"        \"top\": 25,\n"
		"        \"right\": 50,\n"
		"        \"bottom\": -25\n"
		"      },\n"
		"      \"style\": {\n"
		"        \"fill\": {\n"
		"          \"visible\": true,\n"
		"          \"colour\": \"#dce9fb\",\n"
		"          \"gradient\": false,\n"
		"          \"endColour\": \"#8fb8e8\",\n"
		"          \"direction\": \"down\"\n"
		"        },\n"
		"        \"line\": {\n"
		"          \"visible\": true,\n"
		"          \"colour\": \"#1f4b7a\",\n"
		"          \"width\": 2,\n"
		"          \"startArrow\": false,\n"
		"          \"endArrow\": false\n"
		"        },\n"
		"        \"text\": {\n"
		"          \"colour\": \"#1b1b1f\",\n"
		"          \"size\": 11\n"
		"        }\n"
		"      },\n"
		"      \"text\": \"Box\"\n"
		"    }\n"
		"  ]\n"
		"}\n";
	// clang-format on

	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);

	fd_document* doc = fd_document_create(t->alloc);
	if (DD_EXPECT(t, doc != NULL))
	{
		fd_object obj = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){-50, 25, 50, -25}, fd_style_default());
		fd_object_set_text(&obj, dd_string_cstr("Box"));
		DD_EXPECT(t, fd_document_add(doc, &obj) != 0);
		dd_error err;
		memset(&err, 0, sizeof err);
		DD_EXPECT_OK(t, fd_document_save(doc, path, &err));
		fd_document_destroy(doc);

		uint8_t* bytes = NULL;
		size_t size = 0;
		DD_EXPECT_OK(t, fd_read_file(path, t->alloc, &bytes, &size, &err));
		if (bytes != NULL)
		{
			DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr(expected)), dd_view_u8_make(bytes, size));
			dd_free(t->alloc, bytes, size);
		}
	}
	fd_test_temp_cleanup(&tmp);
}

static void utf8_round_trip(dd_test* t)
{
	uint8_t out[4];
	DD_EXPECT_EQ_U64(t, 4, fd_utf8_encode(0x1F600u, out));
	DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr("\xF0\x9F\x98\x80")), dd_view_u8_make(out, 4));
	DD_EXPECT_EQ_U64(t, 0, fd_utf8_encode(0xD800u, out));

	const dd_string accented = dd_string_cstr("caf\xC3\xA9 na\xC3\xAFve");
	size_t at = 0;
	uint32_t decoded[16] = {0};
	size_t n = 0;
	while (at < accented.len && n < 16)
	{
		decoded[n++] = fd_utf8_decode(accented, &at);
	}
	DD_EXPECT_EQ_U64(t, 10, n);
	DD_EXPECT_EQ_U64(t, 0x00E9u, decoded[3]);
	DD_EXPECT_EQ_U64(t, 0x00EFu, decoded[7]);

	DD_EXPECT_EQ_U64(t, 0, fd_utf8_fit(dd_string_cstr(""), 4));
	DD_EXPECT_EQ_U64(t, 1,
	                 fd_utf8_fit(dd_string_cstr("a\xF0\x9F\x98\x80"
	                                            "b"),
	                             4));
}

static void caret_stops_never_split_a_code_point(dd_test* t)
{
	/* "a", U+1F600 in UTF-8 (4 bytes), "b": 6 bytes, 3 characters. */
	const dd_string text = dd_string_cstr("a\xF0\x9F\x98\x80"
	                                      "b");

	DD_EXPECT_EQ_U64(t, 1, fd_utf8_previous(text, 5));
	DD_EXPECT_EQ_U64(t, 5, fd_utf8_previous(text, 6));
	DD_EXPECT_EQ_U64(t, 0, fd_utf8_previous(text, 1));
	DD_EXPECT_EQ_U64(t, 0, fd_utf8_previous(text, 0));

	DD_EXPECT_EQ_U64(t, 5, fd_utf8_next(text, 1));
	DD_EXPECT_EQ_U64(t, 1, fd_utf8_next(text, 0));
	DD_EXPECT_EQ_U64(t, 6, fd_utf8_next(text, 5));
	DD_EXPECT_EQ_U64(t, 6, fd_utf8_next(text, 6));

	/* An invalid trailing byte is stepped over one byte at a time. */
	const dd_string lone = dd_string_cstr("x\xED");
	DD_EXPECT_EQ_U64(t, 1, fd_utf8_previous(lone, 2));
	DD_EXPECT_EQ_U64(t, 2, fd_utf8_next(lone, 1));
}

static const dd_test_case json_cases[] = {
	{"parsing_skips_a_byte_order_mark", parsing_skips_a_byte_order_mark},
	{"malformed_json_fails", malformed_json_fails},
	{"deep_nesting_is_refused", deep_nesting_is_refused},
	{"readers_fall_back_on_missing_or_mistyped_members", readers_fall_back_on_missing_or_mistyped_members},
	{"a_saved_document_keeps_its_layout", a_saved_document_keeps_its_layout},
	{"utf8_round_trip", utf8_round_trip},
	{"caret_stops_never_split_a_code_point", caret_stops_never_split_a_code_point},
};

const dd_test_suite fd_json_suite = {
	"json",
	json_cases,
	sizeof json_cases / sizeof json_cases[0],
};
