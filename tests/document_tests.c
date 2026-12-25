#if !defined(_WIN32)
#define _DEFAULT_SOURCE
#endif

#include "dd_test.h"
#include "fd.h"
#include "fd_test_temp.h"
#include "libdesktop/sys/file.h"

#include <math.h>
#include <string.h>
#if !defined(_WIN32)
#include <sys/stat.h>
#include <unistd.h>
#endif

static bool round_trip_object(dd_test* t, const fd_object* obj, fd_object* out)
{
	fd_text text;
	fd_text_init(&text, t->alloc);
	fd_json_out w;
	fd_json_out_init(&w, &text);
	fd_object_to_json(obj, &w);
	DD_EXPECT(t, !text.failed);

	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	const dd_status st = fd_json_parse(fd_text_string(&text), t->alloc, &doc, &err);
	fd_text_free(&text);
	if (!DD_EXPECT_OK(t, st))
	{
		return false;
	}
	*out = fd_object_from_json(doc.doc, txt_json_root(doc.doc));
	fd_json_free(&doc);
	return true;
}

static void colour_hex_round_trip(dd_test* t)
{
	char hex[8];
	fd_colour_to_hex(fd_rgb(0, 0, 0), hex);
	DD_EXPECT_STR(t, "#000000", dd_string_cstr(hex));
	fd_colour_to_hex(fd_rgb(255, 255, 255), hex);
	DD_EXPECT_STR(t, "#ffffff", dd_string_cstr(hex));
	fd_colour_to_hex(fd_rgb(0x12, 0x34, 0x56), hex);
	DD_EXPECT_STR(t, "#123456", dd_string_cstr(hex));

	DD_EXPECT_EQ_U64(t, fd_rgb(0x12, 0x34, 0x56), fd_colour_from_hex(dd_string_cstr("#123456"), 0));
	DD_EXPECT_EQ_U64(t, fd_rgb(0xAB, 0xCD, 0xEF), fd_colour_from_hex(dd_string_cstr("#ABCDEF"), 0));

	const fd_colour original = fd_rgb(12, 200, 7);
	fd_colour_to_hex(original, hex);
	DD_EXPECT_EQ_U64(t, original, fd_colour_from_hex(dd_string_cstr(hex), 0));
}

static void colour_hex_rejects_bad_input(dd_test* t)
{
	const fd_colour fallback = fd_rgb(1, 2, 3);
	DD_EXPECT_EQ_U64(t, fallback, fd_colour_from_hex(dd_string_cstr(""), fallback));
	DD_EXPECT_EQ_U64(t, fallback, fd_colour_from_hex(dd_string_cstr("123456"), fallback));
	DD_EXPECT_EQ_U64(t, fallback, fd_colour_from_hex(dd_string_cstr("#12345"), fallback));
	DD_EXPECT_EQ_U64(t, fallback, fd_colour_from_hex(dd_string_cstr("#1234567"), fallback));
	DD_EXPECT_EQ_U64(t, fallback, fd_colour_from_hex(dd_string_cstr("#12345g"), fallback));
}

static void every_shape_kind_has_a_stable_name(dd_test* t)
{
	for (int i = 0; i < FD_SHAPE_COUNT; ++i)
	{
		const fd_shape kind = (fd_shape)i;
		DD_EXPECT(t, fd_shape_from_name(fd_shape_name(kind), FD_SHAPE_ELLIPSE) == kind);
	}
	DD_EXPECT(t, fd_shape_from_name(dd_string_cstr("banana"), FD_SHAPE_CLOUD) == FD_SHAPE_CLOUD);
}

static void object_round_trip(dd_test* t)
{
	fd_style style = fd_style_default();
	style.has_fill = false;
	style.fill = fd_rgb(200, 100, 50);
	style.gradient = true;
	style.fill_end = fd_rgb(10, 20, 30);
	style.direction = FD_GRADIENT_RIGHT;
	style.line = fd_rgb(1, 2, 3);
	style.line_width = 7;
	style.start_arrow = true;
	style.text_colour = fd_rgb(9, 8, 7);
	style.font_size = 21;

	fd_object original = fd_object_make(FD_SHAPE_CYLINDER, (ld_rect){-100, 50, 100, -50}, style);
	fd_object_set_text(&original, dd_string_cstr("caf\xC3\xA9 \xE4\xBD\xA0\xE5\xA5\xBD"));

	fd_object restored;
	if (!round_trip_object(t, &original, &restored))
	{
		return;
	}
	DD_EXPECT(t, restored.kind == FD_SHAPE_CYLINDER);
	DD_EXPECT(t, fd_rect_equal(restored.position, original.position));
	DD_EXPECT(t, dd_string_eq(fd_object_text(&restored), fd_object_text(&original)));
	DD_EXPECT(t, !restored.style.has_fill);
	DD_EXPECT_EQ_U64(t, style.fill, restored.style.fill);
	DD_EXPECT(t, restored.style.gradient);
	DD_EXPECT_EQ_U64(t, style.fill_end, restored.style.fill_end);
	DD_EXPECT(t, restored.style.direction == FD_GRADIENT_RIGHT);
	DD_EXPECT_EQ_I64(t, 7, restored.style.line_width);
	DD_EXPECT(t, restored.style.start_arrow);
	DD_EXPECT(t, !restored.style.end_arrow);
	DD_EXPECT_EQ_I64(t, 21, restored.style.font_size);
	DD_EXPECT(t, fd_style_equal(&restored.style, &style));
}

static void the_widest_line_survives_a_round_trip(dd_test* t)
{
	fd_style style = fd_style_default();
	style.line_width = FD_LINE_WIDTH_MAX;
	const fd_object original = fd_object_make(FD_SHAPE_LINE, (ld_rect){-100, 50, 100, -50}, style);
	fd_object restored;
	if (round_trip_object(t, &original, &restored))
	{
		DD_EXPECT_EQ_I64(t, FD_LINE_WIDTH_MAX, restored.style.line_width);
	}
}

static bool text_contains(dd_string haystack, const char* needle)
{
	const size_t n = strlen(needle);
	if (n == 0)
	{
		return true;
	}
	for (size_t i = 0; i + n <= haystack.len; ++i)
	{
		if (memcmp(haystack.p + i, needle, n) == 0)
		{
			return true;
		}
	}
	return false;
}

static void styles_from_older_documents_ignore_removed_properties(dd_test* t)
{
	static const char input[] =
		"{\"fill\":{\"visible\":true,\"colour\":\"#102030\",\"gradient\":true,\"direction\":\"upRight\"},"
		"\"line\":{\"colour\":\"#405060\",\"width\":5,\"dash\":\"dashDot\",\"roundJoins\":false,\"endArrow\":true},"
		"\"text\":{\"colour\":\"#708090\",\"size\":14,\"bold\":true,\"italic\":true}}";
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	if (!DD_EXPECT_OK(t, fd_json_parse(dd_string_cstr(input), t->alloc, &doc, &err)))
	{
		return;
	}
	const fd_style def = fd_style_default();
	const fd_style style = fd_style_from_json(doc.doc, txt_json_root(doc.doc), &def);
	fd_json_free(&doc);

	DD_EXPECT_EQ_U64(t, fd_rgb(0x10, 0x20, 0x30), style.fill);
	DD_EXPECT(t, style.gradient);
	DD_EXPECT(t, style.direction == FD_GRADIENT_DOWN);
	DD_EXPECT_EQ_U64(t, fd_rgb(0x40, 0x50, 0x60), style.line);
	DD_EXPECT_EQ_I64(t, 5, style.line_width);
	DD_EXPECT(t, style.end_arrow);
	DD_EXPECT_EQ_U64(t, fd_rgb(0x70, 0x80, 0x90), style.text_colour);
	DD_EXPECT_EQ_I64(t, 14, style.font_size);

	fd_text text;
	fd_text_init(&text, t->alloc);
	fd_json_out w;
	fd_json_out_init(&w, &text);
	fd_style_to_json(&style, &w);
	const dd_string written = fd_text_string(&text);
	static const char* const removed[] = {"dash", "roundJoins", "bold", "italic"};
	for (size_t i = 0; i < sizeof removed / sizeof removed[0]; ++i)
	{
		DD_EXPECT(t, !text_contains(written, removed[i]));
	}
	fd_text_free(&text);
}

static void an_older_document_with_removed_properties_still_opens(dd_test* t)
{
	static const char content[] =
		"{\"format\":\"fast-draw\",\"version\":2,\"page\":{\"width\":1100,\"height\":850},"
		"\"objects\":[{\"shape\":\"diamond\",\"position\":{\"left\":-50,\"top\":40,\"right\":50,\"bottom\":-40},"
		"\"style\":{\"fill\":{\"direction\":\"downRight\"},\"line\":{\"dash\":\"dot\",\"roundJoins\":true},"
		"\"text\":{\"bold\":true}},\"text\":\"Decide\"}]}";

	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);

	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr(content)), &err));

	fd_document* doc = fd_document_create(t->alloc);
	if (DD_EXPECT(t, doc != NULL))
	{
		DD_EXPECT_OK(t, fd_document_load(doc, path, &err));
		DD_EXPECT_EQ_U64(t, 1, doc->count);
		if (doc->count != 0)
		{
			const fd_style def = fd_style_default();
			DD_EXPECT(t, doc->objects[0].kind == FD_SHAPE_DIAMOND);
			DD_EXPECT_STR(t, "Decide", fd_object_text(&doc->objects[0]));
			DD_EXPECT(t, fd_style_equal(&doc->objects[0].style, &def));
		}
		fd_document_destroy(doc);
	}
	fd_test_temp_cleanup(&tmp);
}

static void unknown_shape_falls_back_to_a_rectangle(dd_test* t)
{
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	if (!DD_EXPECT_OK(t, fd_json_parse(dd_string_cstr("{\"shape\":\"banana\",\"position\":{}}"), t->alloc, &doc, &err)))
	{
		return;
	}
	const fd_object restored = fd_object_from_json(doc.doc, txt_json_root(doc.doc));
	fd_json_free(&doc);
	DD_EXPECT(t, restored.kind == FD_SHAPE_RECTANGLE);
}

static void wild_coordinates_in_a_file_are_clamped(dd_test* t)
{
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	if (!DD_EXPECT_OK(
			t, fd_json_parse(dd_string_cstr(
								 "{\"shape\":\"rectangle\",\"position\":{\"left\":-1e30,\"top\":1e30,\"right\":1e30,"
								 "\"bottom\":-1e30}}"),
	                         t->alloc, &doc, &err)))
	{
		return;
	}
	const fd_object restored = fd_object_from_json(doc.doc, txt_json_root(doc.doc));
	fd_json_free(&doc);

	DD_EXPECT(t, restored.position.left >= -1000000);
	DD_EXPECT(t, restored.position.right <= 1000000);
	DD_EXPECT(t, restored.position.top <= 1000000);
	DD_EXPECT(t, restored.position.bottom >= -1000000);

	const ld_rect bounds = fd_object_bounds(&restored);
	DD_EXPECT(t, bounds.left < bounds.right);
	DD_EXPECT(t, bounds.top < bounds.bottom);
}

static void object_list_round_trip(dd_test* t)
{
	const fd_style def = fd_style_default();
	const fd_object objects[2] = {
		fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, def),
		fd_object_make(FD_SHAPE_ARROW, (ld_rect){0, 0, 40, -40}, def),
	};
	fd_text text;
	fd_text_init(&text, t->alloc);
	fd_json_out w;
	fd_json_out_init(&w, &text);
	fd_objects_to_json(objects, 2, &w);

	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	const dd_status st = fd_json_parse(fd_text_string(&text), t->alloc, &doc, &err);
	fd_text_free(&text);
	if (!DD_EXPECT_OK(t, st))
	{
		return;
	}
	DD_EXPECT_EQ_U64(t, 2, txt_json_element_count(doc.doc, txt_json_root(doc.doc)));

	fd_object* restored = NULL;
	uint32_t count = 0;
	DD_EXPECT_OK(t, fd_objects_from_json(doc.doc, txt_json_root(doc.doc), t->alloc, &restored, &count, &err));
	fd_json_free(&doc);
	if (restored != NULL)
	{
		DD_EXPECT_EQ_U64(t, 2, count);
		if (count == 2)
		{
			DD_EXPECT(t, restored[0].kind == FD_SHAPE_ELLIPSE);
			DD_EXPECT(t, restored[1].kind == FD_SHAPE_ARROW);
			DD_EXPECT_EQ_U64(t, 0, restored[0].id);
		}
		fd_objects_free(t->alloc, restored, count);
	}
}

static void object_list_rejects_non_arrays(dd_test* t)
{
	fd_json_doc doc;
	dd_error err;
	memset(&doc, 0, sizeof doc);
	memset(&err, 0, sizeof err);
	if (!DD_EXPECT_OK(t, fd_json_parse(dd_string_cstr("{}"), t->alloc, &doc, &err)))
	{
		return;
	}
	fd_object* out = NULL;
	uint32_t count = 0;
	DD_EXPECT_STATUS(t, DD_MALFORMED,
	                 fd_objects_from_json(doc.doc, txt_json_root(doc.doc), t->alloc, &out, &count, &err));
	DD_EXPECT(t, out == NULL);
	fd_json_free(&doc);
}

static void hit_testing_uses_the_real_outline(dd_test* t)
{
	const fd_object diamond = fd_object_make(FD_SHAPE_DIAMOND, (ld_rect){-100, 100, 100, -100}, fd_style_default());
	DD_EXPECT(t, fd_object_hit_test(&diamond, (ld_point){0, 0}, 2));
	DD_EXPECT(t, !fd_object_hit_test(&diamond, (ld_point){-95, 95}, 2));

	fd_style style = fd_style_default();
	style.line_width = 2;
	const fd_object line = fd_object_make(FD_SHAPE_LINE, (ld_rect){0, 0, 100, -100}, style);
	DD_EXPECT(t, fd_object_hit_test(&line, (ld_point){50, -50}, 4));
	DD_EXPECT(t, !fd_object_hit_test(&line, (ld_point){90, -10}, 4));
}

static void hit_testing_honours_the_tolerance_at_the_edge(dd_test* t)
{
	fd_style style = fd_style_default();
	style.line_width = 1;
	const fd_object box = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, style);

	DD_EXPECT(t, fd_object_hit_test(&box, (ld_point){-8, 50}, 10));
	DD_EXPECT(t, !fd_object_hit_test(&box, (ld_point){-40, 50}, 10));
	DD_EXPECT(t, !fd_object_hit_test(&box, (ld_point){50, 400}, 10));
}

static void selection_rectangle_containment(dd_test* t)
{
	const fd_object obj = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	DD_EXPECT(t, fd_object_within(&obj, (ld_rect){-10, 110, 110, -10}));
	DD_EXPECT(t, !fd_object_within(&obj, (ld_rect){10, 90, 90, 10}));
}

static void selection_rectangle_containment_for_straight_lines(dd_test* t)
{
	const fd_object horiz = fd_object_make(FD_SHAPE_LINE, (ld_rect){500, 200, 700, 200}, fd_style_default());
	const fd_object vert = fd_object_make(FD_SHAPE_ARROW, (ld_rect){500, 200, 500, -200}, fd_style_default());
	const ld_rect band = {-10, 110, 110, -10};

	DD_EXPECT(t, !fd_object_within(&horiz, band));
	DD_EXPECT(t, !fd_object_within(&vert, band));
	DD_EXPECT(t, fd_object_within(&horiz, (ld_rect){490, 210, 710, 190}));
	DD_EXPECT(t, fd_object_within(&vert, (ld_rect){490, 210, 510, -210}));
	DD_EXPECT(t, !fd_object_within(&horiz, (ld_rect){490, 210, 600, 190}));
}

static void shift_dragging_a_corner_keeps_a_square_pinned_on_the_opposite_corner(dd_test* t)
{
	static const int32_t corners[] = {0, 2, 4, 6};
	const ld_rect start = {0, 100, 200, 0};

	for (size_t i = 0; i < sizeof corners / sizeof corners[0]; ++i)
	{
		const int32_t handle = corners[i];
		fd_object box = fd_object_make(FD_SHAPE_RECTANGLE, start, fd_style_default());
		const int32_t opposite = (handle + 4) % 8;
		const ld_point pinned = fd_object_handle(&box, opposite);
		const ld_point grabbed = fd_object_handle(&box, handle);
		const ld_point target = {grabbed.x + (grabbed.x == 0 ? -150 : 150), grabbed.y + (grabbed.y == 0 ? -20 : 20)};
		fd_object_move_handle(&box, handle, fd_square_corner_target(start, handle, target));

		const ld_rect result = fd_rect_normalized(box.position);
		DD_EXPECT_EQ_I64(t, result.right - result.left, result.bottom - result.top);
		DD_EXPECT_EQ_I64(t, 350, result.right - result.left);
		const ld_point after = fd_object_handle(&box, opposite);
		DD_EXPECT(t, after.x == pinned.x && after.y == pinned.y);
	}

	const ld_point edge_target = fd_square_corner_target(start, 3, (ld_point){260, 37});
	DD_EXPECT(t, edge_target.x == 260 && edge_target.y == 37);

	const ld_rect click = {10, 10, 10, 10};
	const ld_point created = fd_square_corner_target(click, 4, (ld_point){60, -100});
	DD_EXPECT(t, created.x == 120 && created.y == -100);
}

static void bounds_grow_with_the_stroke_and_arrows(dd_test* t)
{
	fd_style style = fd_style_default();
	style.line_width = 4;
	const fd_object plain = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, style);
	DD_EXPECT_EQ_I64(t, -6, fd_object_bounds(&plain).left);

	style.end_arrow = true;
	const fd_object arrow = fd_object_make(FD_SHAPE_ARROW, (ld_rect){0, 100, 100, 0}, style);
	DD_EXPECT(t, fd_object_bounds(&arrow).left < fd_object_bounds(&plain).left);
}

static void handle_counts(dd_test* t)
{
	const fd_object box = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	DD_EXPECT_EQ_I64(t, 8, fd_object_handle_count(&box));
	const ld_point b0 = fd_object_handle(&box, 0);
	const ld_point b4 = fd_object_handle(&box, 4);
	DD_EXPECT(t, b0.x == 0 && b0.y == 100);
	DD_EXPECT(t, b4.x == 100 && b4.y == 0);

	const fd_object line = fd_object_make(FD_SHAPE_ARROW, (ld_rect){0, 100, 100, 0}, fd_style_default());
	DD_EXPECT_EQ_I64(t, 2, fd_object_handle_count(&line));
	const ld_point l1 = fd_object_handle(&line, 1);
	DD_EXPECT(t, l1.x == 100 && l1.y == 0);
}

static void document_z_order(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const uint64_t first = fd_document_add(d, &r);
	const uint64_t second = fd_document_add(d, &e);

	DD_EXPECT_EQ_U64(t, first, d->objects[0].id);
	fd_document_move_to_front(d, first);
	DD_EXPECT_EQ_U64(t, first, d->objects[d->count - 1].id);
	fd_document_move_backward(d, first);
	DD_EXPECT_EQ_U64(t, first, d->objects[0].id);
	DD_EXPECT_EQ_U64(t, second, d->objects[d->count - 1].id);
	fd_document_destroy(d);
}

static void every_object_gets_its_own_id(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const uint64_t first = fd_document_add(d, &r);
	const uint64_t second = fd_document_add(d, &e);

	DD_EXPECT(t, first != 0);
	DD_EXPECT(t, first != second);
	DD_EXPECT(t, fd_document_find(d, first) != NULL);
	DD_EXPECT(t, fd_document_contains(d, second));

	fd_document_remove(d, first);
	DD_EXPECT(t, fd_document_find(d, first) == NULL);
	DD_EXPECT(t, fd_document_contains(d, second));
	DD_EXPECT(t, fd_document_find(d, 0) == NULL);
	fd_document_destroy(d);
}

static void ids_survive_undo_so_a_selection_can_be_restored(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const uint64_t kept = fd_document_add(d, &r);

	fd_document_begin_change(d);
	fd_object_offset(fd_document_find(d, kept), 50, 0);
	const uint64_t added = fd_document_add(d, &e);
	fd_document_commit_change(d);

	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT(t, fd_document_contains(d, kept));
	DD_EXPECT(t, fd_rect_equal(fd_document_find(d, kept)->position, (ld_rect){0, 100, 100, 0}));
	DD_EXPECT(t, !fd_document_contains(d, added));

	DD_EXPECT(t, fd_document_redo(d));
	DD_EXPECT(t, fd_document_contains(d, kept));
	DD_EXPECT(t, fd_document_contains(d, added));
	fd_document_destroy(d);
}

static void an_id_is_never_reused_after_undo(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());

	fd_document_begin_change(d);
	const uint64_t first = fd_document_add(d, &r);
	fd_document_commit_change(d);

	DD_EXPECT(t, fd_document_undo(d));

	fd_document_begin_change(d);
	const uint64_t second = fd_document_add(d, &e);
	fd_document_commit_change(d);

	DD_EXPECT(t, first != second);
	DD_EXPECT(t, !fd_document_contains(d, first));
	fd_document_destroy(d);
}

static void document_topmost_object_wins(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	(void)fd_document_add(d, &r);
	const uint64_t top = fd_document_add(d, &r);

	DD_EXPECT_EQ_U64(t, top, fd_document_object_at(d, (ld_point){50, 50}, 2));
	DD_EXPECT_EQ_U64(t, 0, fd_document_object_at(d, (ld_point){500, 500}, 2));
	fd_document_destroy(d);
}

static void undo_and_redo_restore_the_object_list(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 50, 50, 0}, fd_style_default());
	(void)fd_document_add(d, &r);
	DD_EXPECT(t, !fd_document_can_undo(d));

	fd_document_begin_change(d);
	(void)fd_document_add(d, &e);
	fd_document_commit_change(d);

	DD_EXPECT_EQ_U64(t, 2, d->count);
	DD_EXPECT(t, fd_document_can_undo(d));
	DD_EXPECT(t, !fd_document_can_redo(d));

	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT_EQ_U64(t, 1, d->count);
	DD_EXPECT(t, d->objects[0].kind == FD_SHAPE_RECTANGLE);
	DD_EXPECT(t, fd_document_can_redo(d));

	DD_EXPECT(t, fd_document_redo(d));
	DD_EXPECT_EQ_U64(t, 2, d->count);
	DD_EXPECT(t, d->objects[1].kind == FD_SHAPE_ELLIPSE);

	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT(t, !fd_document_undo(d));
	fd_document_destroy(d);
}

static void undo_tracks_edits_to_existing_objects(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t id = fd_document_add(d, &r);

	fd_document_begin_change(d);
	fd_object_offset(fd_document_find(d, id), 40, -40);
	fd_object_set_text(fd_document_find(d, id), dd_string_cstr("moved"));
	fd_document_commit_change(d);

	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT(t, fd_rect_equal(fd_document_find(d, id)->position, (ld_rect){0, 100, 100, 0}));
	DD_EXPECT_EQ_U64(t, 0, fd_document_find(d, id)->text_len);
	fd_document_destroy(d);
}

static void an_edit_that_changes_nothing_leaves_no_history(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	(void)fd_document_add(d, &r);

	fd_document_begin_change(d);
	fd_document_commit_change(d);
	DD_EXPECT(t, !fd_document_can_undo(d));

	fd_document_begin_change(d);
	fd_object_offset(&d->objects[0], 0, 0);
	fd_document_commit_change(d);
	DD_EXPECT(t, !fd_document_can_undo(d));
	fd_document_destroy(d);
}

static void nested_changes_collapse_into_one_step(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());

	fd_document_begin_change(d);
	(void)fd_document_add(d, &r);
	fd_document_begin_change(d);
	(void)fd_document_add(d, &e);
	fd_document_commit_change(d);
	fd_document_commit_change(d);

	DD_EXPECT_EQ_U64(t, 2, d->count);
	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT_EQ_U64(t, 0, d->count);
	fd_document_destroy(d);
}

static void a_batch_is_added_whole_or_not_at_all(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	fd_object batch[20];
	for (uint32_t i = 0; i < 20; ++i)
	{
		const int32_t x = (int32_t)i * 20;
		batch[i] = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){x, 10, x + 10, 0}, fd_style_default());
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	(void)fd_document_add(d, &r);
	DD_EXPECT(t, d->capacity < 21);

	/* Twenty more need a larger array: refused, no object is added. */
	uint64_t first = 0;
	dd_tally_refuse_nth(&t->tally, 1);
	DD_EXPECT(t, !fd_document_add_all(d, batch, 20, &first));
	t->tally.refuse_at = 0;
	DD_EXPECT_EQ_U64(t, 1, d->count);
	DD_EXPECT(t, !fd_document_can_undo(d));

	if (DD_EXPECT(t, fd_document_add_all(d, batch, 20, &first)) && DD_EXPECT_EQ_U64(t, 21, d->count))
	{
		for (uint32_t i = 0; i < 20; ++i)
		{
			DD_EXPECT_EQ_I64(t, (int64_t)i + 1, fd_document_index(d, first + i));
		}
		DD_EXPECT(t, fd_document_undo(d));
		DD_EXPECT_EQ_U64(t, 1, d->count);
	}
	fd_document_destroy(d);
}

static void editing_an_object_in_place_marks_the_document_modified(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t id = fd_document_add(d, &r);
	fd_document_mark_saved(d, d->state);

	fd_document_begin_change(d);
	fd_object_offset(fd_document_find(d, id), 50, 0);
	fd_document_commit_change(d);
	DD_EXPECT(t, fd_document_modified(d));

	fd_document_mark_saved(d, d->state);
	fd_document_begin_change(d);
	fd_document_find(d, id)->style.line_width = 9;
	fd_document_commit_change(d);
	DD_EXPECT(t, fd_document_modified(d));

	fd_document_mark_saved(d, d->state);
	fd_document_begin_change(d);
	fd_object_set_text(fd_document_find(d, id), dd_string_cstr("label"));
	fd_document_commit_change(d);
	DD_EXPECT(t, fd_document_modified(d));
	fd_document_destroy(d);
}

static void a_change_that_does_nothing_leaves_the_document_unmodified(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	(void)fd_document_add(d, &r);
	fd_document_mark_saved(d, d->state);

	fd_document_begin_change(d);
	fd_document_commit_change(d);

	DD_EXPECT(t, !fd_document_modified(d));
	DD_EXPECT(t, !fd_document_can_undo(d));
	fd_document_destroy(d);
}

static void undo_is_refused_while_a_change_is_in_progress(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	(void)fd_document_add(d, &r);

	fd_document_begin_change(d);
	(void)fd_document_add(d, &e);
	fd_document_commit_change(d);
	DD_EXPECT(t, fd_document_can_undo(d));

	fd_document_begin_change(d);
	DD_EXPECT(t, !fd_document_undo(d));
	DD_EXPECT(t, !fd_document_redo(d));
	fd_document_commit_change(d);

	DD_EXPECT(t, fd_document_undo(d));
	DD_EXPECT_EQ_U64(t, 1, d->count);
	fd_document_destroy(d);
}

static void an_undo_refused_for_memory_changes_nothing(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (!DD_EXPECT(t, d != NULL))
	{
		return;
	}
	const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
	(void)fd_document_add(d, &r);
	fd_document_begin_change(d);
	(void)fd_document_add(d, &e);
	fd_document_commit_change(d);
	DD_EXPECT(t, d->capacity != d->count);

	/* Keeping the current objects for Redo needs an exact copy of them; refused, the step is too. */
	dd_tally_refuse_nth(&t->tally, 1);
	const bool undone = fd_document_undo(d);
	t->tally.refuse_at = 0;
	if (DD_EXPECT(t, !undone) && DD_EXPECT_EQ_U64(t, 2, d->count))
	{
		DD_EXPECT(t, d->objects[1].kind == FD_SHAPE_ELLIPSE);
		DD_EXPECT(t, fd_document_can_undo(d) && !fd_document_can_redo(d));

		DD_EXPECT(t, fd_document_undo(d));
		DD_EXPECT_EQ_U64(t, 1, d->count);
		DD_EXPECT(t, fd_document_redo(d));
		if (DD_EXPECT_EQ_U64(t, 2, d->count))
		{
			DD_EXPECT(t, d->objects[1].kind == FD_SHAPE_ELLIPSE);
		}
	}
	fd_document_destroy(d);
}

static void loading_clears_the_history(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);

	fd_document* saved = fd_document_create(t->alloc);
	fd_document* d = fd_document_create(t->alloc);
	if (DD_EXPECT(t, saved != NULL && d != NULL))
	{
		const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
		const fd_object e = fd_object_make(FD_SHAPE_ELLIPSE, (ld_rect){0, 10, 10, 0}, fd_style_default());
		(void)fd_document_add(saved, &r);
		dd_error err;
		memset(&err, 0, sizeof err);
		DD_EXPECT_OK(t, fd_document_save(saved, path, &err));

		fd_document_begin_change(d);
		(void)fd_document_add(d, &e);
		fd_document_commit_change(d);
		DD_EXPECT(t, fd_document_can_undo(d));

		DD_EXPECT_OK(t, fd_document_load(d, path, &err));
		DD_EXPECT(t, !fd_document_can_undo(d));
		DD_EXPECT(t, !fd_document_can_redo(d));
	}
	fd_document_destroy(saved);
	fd_document_destroy(d);
	fd_test_temp_cleanup(&tmp);
}

static void loading_caps_an_absurd_page_size(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);

	dd_error err;
	memset(&err, 0, sizeof err);
	static const char huge[] =
		"{\"format\":\"fast-draw\",\"version\":2,\"page\":{\"width\":2000000000,\"height\":2000000000},\"objects\":[]}";
	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr(huge)), &err));

	fd_document* d = fd_document_create(t->alloc);
	if (DD_EXPECT(t, d != NULL))
	{
		DD_EXPECT_OK(t, fd_document_load(d, path, &err));
		DD_EXPECT(t, d->page.width > 0 && d->page.width <= FD_MAX_PAGE);
		DD_EXPECT(t, d->page.height > 0 && d->page.height <= FD_MAX_PAGE);
		fd_document_destroy(d);
	}

	static const char a3_json[] =
		"{\"format\":\"fast-draw\",\"version\":2,\"page\":{\"width\":1654,\"height\":1169},\"objects\":[]}";
	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr(a3_json)), &err));
	fd_document* a3 = fd_document_create(t->alloc);
	if (DD_EXPECT(t, a3 != NULL))
	{
		DD_EXPECT_OK(t, fd_document_load(a3, path, &err));
		DD_EXPECT_EQ_I64(t, 1654, a3->page.width);
		DD_EXPECT_EQ_I64(t, 1169, a3->page.height);
		fd_document_destroy(a3);
	}
	fd_test_temp_cleanup(&tmp);
}

static void style_delta_only_copies_what_changed(dd_test* t)
{
	const fd_style before = fd_style_default();
	fd_style after = before;
	after.line_width = 9;

	fd_style target = fd_style_default();
	target.fill = fd_rgb(1, 2, 3);
	target.line = fd_rgb(4, 5, 6);
	target.line_width = 2;

	fd_style_apply_delta(&before, &after, &target);

	DD_EXPECT_EQ_I64(t, 9, target.line_width);
	DD_EXPECT_EQ_U64(t, fd_rgb(1, 2, 3), target.fill);
	DD_EXPECT_EQ_U64(t, fd_rgb(4, 5, 6), target.line);
}

static void style_delta_copies_every_changed_field(dd_test* t)
{
	const fd_style before = fd_style_default();
	fd_style after = before;
	after.has_fill = !before.has_fill;
	after.gradient = !before.gradient;
	after.direction = FD_GRADIENT_RIGHT;
	after.end_arrow = !before.end_arrow;
	after.font_size = before.font_size + 5;
	after.text_colour = fd_rgb(1, 2, 3);

	fd_style target = fd_style_default();
	fd_style_apply_delta(&before, &after, &target);

	DD_EXPECT(t, target.has_fill == after.has_fill);
	DD_EXPECT(t, target.gradient == after.gradient);
	DD_EXPECT(t, target.direction == FD_GRADIENT_RIGHT);
	DD_EXPECT(t, target.end_arrow == after.end_arrow);
	DD_EXPECT_EQ_I64(t, after.font_size, target.font_size);
	DD_EXPECT_EQ_U64(t, after.text_colour, target.text_colour);
}

static void file_text_round_trip(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".json", path_buf);

	static const char content[] = "{\"format\":\"fast-draw\",\"text\":\"caf\\u00e9\"}";
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr(content)), &err));

	uint8_t* bytes = NULL;
	size_t size = 0;
	DD_EXPECT_OK(t, fd_read_file(path, t->alloc, &bytes, &size, &err));
	if (bytes != NULL)
	{
		DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr(content)), dd_view_u8_make(bytes, size));
		dd_free(t->alloc, bytes, size);
	}

	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr("{}")), &err));
	bytes = NULL;
	size = 0;
	DD_EXPECT_OK(t, fd_read_file(path, t->alloc, &bytes, &size, &err));
	if (bytes != NULL)
	{
		DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr("{}")), dd_view_u8_make(bytes, size));
		dd_free(t->alloc, bytes, size);
	}
	fd_test_temp_cleanup(&tmp);
}

static void reading_a_missing_file_fails(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".json", path_buf);

	uint8_t* bytes = NULL;
	size_t size = 0;
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_STATUS(t, DD_NOT_FOUND, fd_read_file(path, t->alloc, &bytes, &size, &err));
	DD_EXPECT(t, bytes == NULL);
	fd_test_temp_cleanup(&tmp);
}

static void reading_a_folder_is_refused(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	uint8_t* bytes = NULL;
	size_t size = 0;
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_STATUS(t, DD_IS_DIRECTORY,
	                 fd_read_file(dd_string_make((const uint8_t*)tmp.root, tmp.root_len), t->alloc, &bytes, &size,
	                              &err));
	DD_EXPECT(t, bytes == NULL && size == 0);
	DD_EXPECT(t, err.text[0] != 0);
	fd_test_temp_cleanup(&tmp);
}

#if !defined(_WIN32)
/* A link to a pipe is refused before it is opened: opening the pipe would wait for a writer that never comes. A link
   to a file still reads. */
static void a_link_to_a_pipe_is_refused_without_waiting(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char pipe_buf[FD_TEST_PATH_MAX];
	char file_buf[FD_TEST_PATH_MAX];
	char pipe_link_buf[FD_TEST_PATH_MAX];
	char file_link_buf[FD_TEST_PATH_MAX];
	(void)fd_test_temp_path(&tmp, ".pipe", pipe_buf);
	const dd_string file = fd_test_temp_path(&tmp, ".json", file_buf);
	const dd_string pipe_link = fd_test_temp_path(&tmp, ".fdr", pipe_link_buf);
	const dd_string file_link = fd_test_temp_path(&tmp, ".fdr", file_link_buf);
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, fd_write_file_atomic(file, dd_string_bytes(dd_string_cstr("{}")), &err));
	if (DD_EXPECT(t, mkfifo(pipe_buf, 0600) == 0) && DD_EXPECT(t, symlink(pipe_buf, pipe_link_buf) == 0) &&
	    DD_EXPECT(t, symlink(file_buf, file_link_buf) == 0))
	{
		uint8_t* bytes = NULL;
		size_t size = 0;
		DD_EXPECT_STATUS(t, DD_UNSUPPORTED, fd_read_file(pipe_link, t->alloc, &bytes, &size, &err));
		DD_EXPECT(t, bytes == NULL && size == 0);

		DD_EXPECT_OK(t, fd_read_file(file_link, t->alloc, &bytes, &size, &err));
		if (bytes != NULL)
		{
			DD_EXPECT_BYTES(t, dd_string_bytes(dd_string_cstr("{}")), dd_view_u8_make(bytes, size));
			dd_free(t->alloc, bytes, size);
		}
	}
	fd_test_temp_cleanup(&tmp);
}
#endif

static void a_file_larger_than_a_drawing_is_refused_before_it_is_read(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);
	dd_error err;
	memset(&err, 0, sizeof err);
	const sys_open_mode mode = {.access = SYS_ACCESS_WRITE, .disposition = SYS_CREATE_ALWAYS, .share = SYS_SHARE_ALL};
	sys_file file;
	if (DD_EXPECT_OK(t, sys_file_open(path, mode, &file, &err)))
	{
		DD_EXPECT_OK(t, sys_file_set_size(&file, (uint64_t)FD_MAX_FILE + 1u, &err));
		sys_file_close(&file);
	}

	/* Nothing is asked of the allocator: the size is refused before the file is read. */
	const uint64_t asked = t->tally.asked;
	uint8_t* bytes = NULL;
	size_t size = 0;
	DD_EXPECT_STATUS(t, DD_TOO_LARGE, fd_read_file(path, t->alloc, &bytes, &size, &err));
	DD_EXPECT_EQ_U64(t, asked, t->tally.asked);
	DD_EXPECT(t, bytes == NULL && size == 0);

	fd_document* d = fd_document_create(t->alloc);
	if (DD_EXPECT(t, d != NULL))
	{
		DD_EXPECT_STATUS(t, DD_TOO_LARGE, fd_document_load(d, path, &err));
		DD_EXPECT_EQ_U64(t, 0, d->path_len);
		fd_document_destroy(d);
	}
	fd_test_temp_cleanup(&tmp);
}

static void a_file_that_is_not_a_drawing_leaves_the_document_as_it_was(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);
	dd_error err;
	memset(&err, 0, sizeof err);
	DD_EXPECT_OK(t, fd_write_file_atomic(path, dd_string_bytes(dd_string_cstr("{\"format\":\"other\",\"objects\":[]}")),
	                                     &err));

	fd_document* d = fd_document_create(t->alloc);
	if (DD_EXPECT(t, d != NULL))
	{
		const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 10, 10, 0}, fd_style_default());
		(void)fd_document_add(d, &r);
		DD_EXPECT_STATUS(t, DD_MALFORMED, fd_document_load(d, path, &err));
		DD_EXPECT_EQ_U64(t, 1, d->count);
		DD_EXPECT_EQ_U64(t, 0, d->path_len);
		fd_document_destroy(d);
	}
	fd_test_temp_cleanup(&tmp);
}

static void document_save_and_load(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);

	fd_document* saved = fd_document_create(t->alloc);
	fd_document* loaded = fd_document_create(t->alloc);
	if (DD_EXPECT(t, saved != NULL && loaded != NULL))
	{
		fd_document_set_paper(saved, fd_rgb(0xF0, 0xF0, 0xE0));
		fd_object obj = fd_object_make(FD_SHAPE_HEXAGON, (ld_rect){-50, 25, 50, -25}, fd_style_default());
		fd_object_set_text(&obj, dd_string_cstr("Gateway"));
		(void)fd_document_add(saved, &obj);

		dd_error err;
		memset(&err, 0, sizeof err);
		DD_EXPECT_OK(t, fd_document_save(saved, path, &err));
		DD_EXPECT(t, !fd_document_modified(saved));

		DD_EXPECT_OK(t, fd_document_load(loaded, path, &err));
		DD_EXPECT_EQ_U64(t, 1, loaded->count);
		DD_EXPECT_EQ_U64(t, fd_rgb(0xF0, 0xF0, 0xE0), loaded->paper);
		if (loaded->count != 0)
		{
			DD_EXPECT(t, loaded->objects[0].kind == FD_SHAPE_HEXAGON);
			DD_EXPECT_STR(t, "Gateway", fd_object_text(&loaded->objects[0]));
			DD_EXPECT(t, loaded->objects[0].id != 0);
		}
	}
	fd_document_destroy(saved);
	fd_document_destroy(loaded);
	fd_test_temp_cleanup(&tmp);
}

static void undoing_back_to_the_saved_drawing_leaves_it_unmodified(dd_test* t)
{
	fd_test_temp tmp;
	if (!fd_test_temp_init(t, &tmp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&tmp, ".fdr", path_buf);
	fd_document* d = fd_document_create(t->alloc);
	if (DD_EXPECT(t, d != NULL))
	{
		const fd_object r = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
		fd_document_begin_change(d);
		const uint64_t id = fd_document_add(d, &r);
		fd_document_commit_change(d);
		dd_error err;
		memset(&err, 0, sizeof err);
		DD_EXPECT_OK(t, fd_document_save(d, path, &err));

		fd_document_begin_change(d);
		fd_object_offset(fd_document_find(d, id), 50, 0);
		fd_document_commit_change(d);
		DD_EXPECT(t, fd_document_modified(d));
		DD_EXPECT(t, fd_document_undo(d) && !fd_document_modified(d));
		DD_EXPECT(t, fd_document_redo(d) && fd_document_modified(d));
		DD_EXPECT(t, fd_document_undo(d) && !fd_document_modified(d));

		/* Before the save is a drawing that was not saved. */
		DD_EXPECT(t, fd_document_undo(d) && fd_document_modified(d) && d->count == 0);
		DD_EXPECT(t, fd_document_redo(d) && !fd_document_modified(d));

		/* A cancelled edit never left the saved drawing. */
		fd_document_begin_change(d);
		fd_document_find(d, id)->style.line_width = 9;
		fd_document_cancel_change(d);
		DD_EXPECT(t, !fd_document_modified(d));

		/* Saved where Undo led, it is the drawing Redo brings back that differs. */
		DD_EXPECT(t, fd_document_undo(d) && d->count == 0);
		DD_EXPECT_OK(t, fd_document_save(d, path, &err));
		DD_EXPECT(t, fd_document_redo(d) && fd_document_modified(d));
		DD_EXPECT(t, fd_document_undo(d) && !fd_document_modified(d));
	}
	fd_document_destroy(d);
	fd_test_temp_cleanup(&tmp);
}

static const dd_test_case document_cases[] = {
	{"colour_hex_round_trip", colour_hex_round_trip},
	{"colour_hex_rejects_bad_input", colour_hex_rejects_bad_input},
	{"every_shape_kind_has_a_stable_name", every_shape_kind_has_a_stable_name},
	{"object_round_trip", object_round_trip},
	{"the_widest_line_survives_a_round_trip", the_widest_line_survives_a_round_trip},
	{"styles_from_older_documents_ignore_removed_properties", styles_from_older_documents_ignore_removed_properties},
	{"an_older_document_with_removed_properties_still_opens", an_older_document_with_removed_properties_still_opens},
	{"unknown_shape_falls_back_to_a_rectangle", unknown_shape_falls_back_to_a_rectangle},
	{"wild_coordinates_in_a_file_are_clamped", wild_coordinates_in_a_file_are_clamped},
	{"object_list_round_trip", object_list_round_trip},
	{"object_list_rejects_non_arrays", object_list_rejects_non_arrays},
	{"hit_testing_uses_the_real_outline", hit_testing_uses_the_real_outline},
	{"hit_testing_honours_the_tolerance_at_the_edge", hit_testing_honours_the_tolerance_at_the_edge},
	{"selection_rectangle_containment", selection_rectangle_containment},
	{"selection_rectangle_containment_for_straight_lines", selection_rectangle_containment_for_straight_lines},
	{"shift_dragging_a_corner_keeps_a_square_pinned_on_the_opposite_corner",
     shift_dragging_a_corner_keeps_a_square_pinned_on_the_opposite_corner},
	{"bounds_grow_with_the_stroke_and_arrows", bounds_grow_with_the_stroke_and_arrows},
	{"handle_counts", handle_counts},
	{"document_z_order", document_z_order},
	{"every_object_gets_its_own_id", every_object_gets_its_own_id},
	{"ids_survive_undo_so_a_selection_can_be_restored", ids_survive_undo_so_a_selection_can_be_restored},
	{"an_id_is_never_reused_after_undo", an_id_is_never_reused_after_undo},
	{"document_topmost_object_wins", document_topmost_object_wins},
	{"undo_and_redo_restore_the_object_list", undo_and_redo_restore_the_object_list},
	{"undo_tracks_edits_to_existing_objects", undo_tracks_edits_to_existing_objects},
	{"an_edit_that_changes_nothing_leaves_no_history", an_edit_that_changes_nothing_leaves_no_history},
	{"nested_changes_collapse_into_one_step", nested_changes_collapse_into_one_step},
	{"a_batch_is_added_whole_or_not_at_all", a_batch_is_added_whole_or_not_at_all},
	{"editing_an_object_in_place_marks_the_document_modified", editing_an_object_in_place_marks_the_document_modified},
	{"a_change_that_does_nothing_leaves_the_document_unmodified",
     a_change_that_does_nothing_leaves_the_document_unmodified},
	{"undo_is_refused_while_a_change_is_in_progress", undo_is_refused_while_a_change_is_in_progress},
	{"an_undo_refused_for_memory_changes_nothing", an_undo_refused_for_memory_changes_nothing},
	{"loading_clears_the_history", loading_clears_the_history},
	{"loading_caps_an_absurd_page_size", loading_caps_an_absurd_page_size},
	{"style_delta_only_copies_what_changed", style_delta_only_copies_what_changed},
	{"style_delta_copies_every_changed_field", style_delta_copies_every_changed_field},
	{"file_text_round_trip", file_text_round_trip},
	{"reading_a_missing_file_fails", reading_a_missing_file_fails},
	{"reading_a_folder_is_refused", reading_a_folder_is_refused},
#if !defined(_WIN32)
	{"a_link_to_a_pipe_is_refused_without_waiting", a_link_to_a_pipe_is_refused_without_waiting},
#endif
	{"a_file_larger_than_a_drawing_is_refused_before_it_is_read",
     a_file_larger_than_a_drawing_is_refused_before_it_is_read},
	{"a_file_that_is_not_a_drawing_leaves_the_document_as_it_was",
     a_file_that_is_not_a_drawing_leaves_the_document_as_it_was},
	{"document_save_and_load", document_save_and_load},
	{"undoing_back_to_the_saved_drawing_leaves_it_unmodified", undoing_back_to_the_saved_drawing_leaves_it_unmodified},
};

const dd_test_suite fd_document_suite = {
	"document",
	document_cases,
	sizeof document_cases / sizeof document_cases[0],
};
