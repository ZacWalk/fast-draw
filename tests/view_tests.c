#include "dd_test.h"
#include "fd.h"

static const fd_object* newest(const fd_view* v)
{
	return v->doc->count == 0 ? NULL : &v->doc->objects[v->doc->count - 1];
}

static void restyling_a_selection_only_changes_that_field_in_the_defaults(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);

	const fd_style defaults = fd_view_effective_style(v);
	DD_EXPECT(t, defaults.has_fill);

	fd_view_create_at(v, FD_SHAPE_LINE, (ld_point){200, 200}, 0);
	DD_EXPECT_EQ_U64(t, 1, v->selection_count);
	DD_EXPECT(t, !fd_view_effective_style(v).has_fill);

	fd_style wider = fd_view_effective_style(v);
	wider.line_width = defaults.line_width + 3;
	fd_view_apply_style(v, &wider);

	const fd_object* line = newest(v);
	DD_EXPECT(t, line != NULL && line->style.line_width == defaults.line_width + 3);
	DD_EXPECT(t, line != NULL && !line->style.has_fill);

	fd_view_clear_selection(v);
	DD_EXPECT(t, fd_view_effective_style(v).has_fill);
	DD_EXPECT_EQ_I64(t, defaults.line_width + 3, fd_view_effective_style(v).line_width);

	fd_view_create_at(v, FD_SHAPE_RECTANGLE, (ld_point){400, 300}, 0);
	const fd_object* box = newest(v);
	DD_EXPECT(t, box != NULL && box->kind == FD_SHAPE_RECTANGLE);
	DD_EXPECT(t, box != NULL && box->style.has_fill);
	DD_EXPECT(t, box != NULL && box->style.has_line);
	DD_EXPECT(t, box != NULL && box->style.line_width == defaults.line_width + 3);

	fd_view_destroy(v);
}

static void restyling_with_nothing_selected_sets_the_defaults(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);

	fd_style restyled = fd_view_effective_style(v);
	restyled.font_size += 4;
	restyled.has_line = false;
	fd_view_apply_style(v, &restyled);

	const fd_style after = fd_view_effective_style(v);
	DD_EXPECT(t, fd_style_equal(&after, &restyled));
	DD_EXPECT_EQ_U64(t, 0, v->doc->count);

	fd_view_destroy(v);
}

static void a_paste_is_refused_while_a_label_is_typed(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);
	fd_view_create_at(v, FD_SHAPE_RECTANGLE, (ld_point){200, 200}, 0);
	fd_text copied;
	fd_text_init(&copied, t->alloc);
	fd_view_copy_text(v, &copied);
	const uint64_t id = v->selection[0];
	fd_view_begin_editing(v, id);

	DD_EXPECT(t, !fd_view_paste_text(v, fd_text_string(&copied)));
	DD_EXPECT_EQ_U64(t, 1, v->doc->count);
	DD_EXPECT(t, v->editing == id && v->selection_count == 1 && v->selection[0] == id);

	fd_view_end_editing(v);
	DD_EXPECT(t, fd_view_paste_text(v, fd_text_string(&copied)));
	DD_EXPECT_EQ_U64(t, 2, v->doc->count);
	fd_text_free(&copied);
	fd_view_destroy(v);
}

static fd_view* nine_selected(dd_test* t)
{
	fd_document* d = fd_document_create(t->alloc);
	if (d == NULL)
	{
		return NULL;
	}
	for (int32_t i = 0; i < 9; ++i)
	{
		const fd_object o = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){i * 30, 20, i * 30 + 20, 0},
		                                   fd_style_default());
		(void)fd_document_add(d, &o);
	}
	fd_view* v = fd_view_create(t->alloc, d);
	if (v != NULL)
	{
		fd_view_select_all(v);
	}
	return v;
}

static void duplicating_or_pasting_adds_every_object_or_none(dd_test* t)
{
	/* Nine more than the nine there need a larger array: whichever allocation is refused, the nine are copied whole
	   or not at all. */
	for (uint32_t n = 1; n <= 12; ++n)
	{
		fd_view* v = nine_selected(t);
		if (!DD_EXPECT(t, v != NULL))
		{
			return;
		}
		fd_text copied;
		fd_text_init(&copied, t->alloc);
		fd_view_copy_text(v, &copied);

		dd_tally_refuse_nth(&t->tally, n);
		fd_view_duplicate_selection(v);
		t->tally.refuse_at = 0;
		DD_EXPECT(t, v->doc->count == 9 || v->doc->count == 18);
		DD_EXPECT_EQ_U64(t, 9, v->selection_count);

		fd_view_select_all(v);
		const uint32_t before = v->doc->count;
		dd_tally_refuse_nth(&t->tally, n);
		(void)fd_view_paste_text(v, fd_text_string(&copied));
		t->tally.refuse_at = 0;
		DD_EXPECT(t, v->doc->count == before || v->doc->count == before + 9);

		fd_text_free(&copied);
		fd_view_destroy(v);
	}
}

/* A device point for a document point, in whole pixels. */
static ld_point device_at(const fd_view* v, ld_point doc)
{
	const ld_pointf p = fd_to_device(fd_view_transform(v), doc);
	return (ld_point){(int32_t)p.x, (int32_t)p.y};
}

static void a_band_selects_what_lies_within_it_at_its_release(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);
	const fd_object o = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t id = fd_document_add(v->doc, &o);

	/* Released with no move after the press: the band still ends where the release is. */
	fd_view_left_down(v, device_at(v, (ld_point){-200, 200}), 0);
	fd_view_left_up(v, device_at(v, (ld_point){300, -50}), 0);
	DD_EXPECT_EQ_U64(t, 1, v->selection_count);
	DD_EXPECT(t, fd_view_is_selected(v, id));
	fd_view_destroy(v);
}

static void a_drag_whose_copy_is_refused_leaves_the_drawing_unmodified(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);
	const fd_object o = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t id = fd_document_add(v->doc, &o);
	fd_document_mark_saved(v->doc, v->doc->state);
	/* Selected first, so the refused allocation is the drag's copy and not the selection's storage. */
	fd_view_select(v, id, false);

	dd_tally_refuse_nth(&t->tally, 1);
	fd_view_left_down(v, device_at(v, (ld_point){50, 50}), 0);
	t->tally.refuse_at = 0;

	DD_EXPECT(t, !fd_document_modified(v->doc));
	DD_EXPECT(t, !fd_document_can_undo(v->doc));
	DD_EXPECT(t, !v->captured && v->drag == FD_DRAG_NONE);
	DD_EXPECT(t, fd_view_is_selected(v, id));
	fd_view_destroy(v);
}

static void a_cancelled_copy_drag_selects_the_originals_again(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	fd_view_set_viewport(v, (ld_size){800, 600}, 1.0);
	const fd_object o = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t first = fd_document_add(v->doc, &o);
	const fd_object other = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){200, 100, 300, 0}, fd_style_default());
	const uint64_t second = fd_document_add(v->doc, &other);
	fd_view_select(v, first, false);
	fd_view_select(v, second, true);

	fd_view_left_down(v, device_at(v, (ld_point){50, 50}), FD_CONTROL);
	fd_view_mouse_move(v, device_at(v, (ld_point){90, 90}), FD_CONTROL);
	DD_EXPECT_EQ_U64(t, 4, v->doc->count);
	DD_EXPECT(t, !fd_view_is_selected(v, first) && !fd_view_is_selected(v, second));

	fd_view_cancel_drag(v);
	DD_EXPECT_EQ_U64(t, 2, v->doc->count);
	DD_EXPECT_EQ_U64(t, 2, v->selection_count);
	DD_EXPECT(t, fd_view_is_selected(v, first) && fd_view_is_selected(v, second));
	DD_EXPECT(t, !fd_document_can_undo(v->doc));
	fd_view_destroy(v);
}

static void a_selection_forgets_a_shape_removed_outside_the_view(dd_test* t)
{
	fd_view* v = fd_view_create(t->alloc, NULL);
	if (!DD_EXPECT(t, v != NULL))
	{
		return;
	}
	const fd_object o = fd_object_make(FD_SHAPE_RECTANGLE, (ld_rect){0, 100, 100, 0}, fd_style_default());
	const uint64_t first = fd_document_add(v->doc, &o);
	const uint64_t second = fd_document_add(v->doc, &o);
	fd_view_select(v, first, false);
	fd_view_select(v, second, true);

	fd_document_remove(v->doc, first);
	fd_view_drop_missing_selection(v);
	DD_EXPECT_EQ_U64(t, 1, v->selection_count);
	DD_EXPECT(t, fd_view_is_selected(v, second) && !fd_view_is_selected(v, first));
	fd_view_destroy(v);
}

static const dd_test_case view_cases[] = {
	{"restyling_a_selection_only_changes_that_field_in_the_defaults",
     restyling_a_selection_only_changes_that_field_in_the_defaults},
	{"restyling_with_nothing_selected_sets_the_defaults", restyling_with_nothing_selected_sets_the_defaults},
	{"a_paste_is_refused_while_a_label_is_typed", a_paste_is_refused_while_a_label_is_typed},
	{"duplicating_or_pasting_adds_every_object_or_none", duplicating_or_pasting_adds_every_object_or_none},
	{"a_band_selects_what_lies_within_it_at_its_release", a_band_selects_what_lies_within_it_at_its_release},
	{"a_drag_whose_copy_is_refused_leaves_the_drawing_unmodified",
     a_drag_whose_copy_is_refused_leaves_the_drawing_unmodified},
	{"a_cancelled_copy_drag_selects_the_originals_again", a_cancelled_copy_drag_selects_the_originals_again},
	{"a_selection_forgets_a_shape_removed_outside_the_view", a_selection_forgets_a_shape_removed_outside_the_view},
};

const dd_test_suite fd_view_suite = {
	"view",
	view_cases,
	sizeof view_cases / sizeof view_cases[0],
};
