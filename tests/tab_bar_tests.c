#include "dd_test.h"
#include "fd_app.h"

static void close_index_moves_selection_to_neighbour_or_none(dd_test* t)
{
	/* Closing the only tab leaves none (-1). */
	DD_EXPECT_EQ_I64(t, -1, fda_close_index(0, 0, 1));
	/* Closing an active middle or first tab stays at that index if one follows, else moves back. */
	DD_EXPECT_EQ_I64(t, 0, fda_close_index(0, 0, 3));
	DD_EXPECT_EQ_I64(t, 1, fda_close_index(1, 1, 3));
	DD_EXPECT_EQ_I64(t, 1, fda_close_index(2, 2, 3));
	/* Closing an inactive tab keeps the active tab's drawing active. */
	DD_EXPECT_EQ_I64(t, 1, fda_close_index(0, 2, 3));
	DD_EXPECT_EQ_I64(t, 0, fda_close_index(2, 0, 3));
}

static void step_index_wraps_around_tab_count(dd_test* t)
{
	DD_EXPECT_EQ_I64(t, 0, fda_step_index(0, 1, 1));
	DD_EXPECT_EQ_I64(t, 0, fda_step_index(0, -1, 1));
	DD_EXPECT_EQ_I64(t, 1, fda_step_index(0, 1, 3));
	DD_EXPECT_EQ_I64(t, 0, fda_step_index(2, 1, 3));
	DD_EXPECT_EQ_I64(t, 2, fda_step_index(0, -1, 3));
	DD_EXPECT_EQ_I64(t, 1, fda_step_index(2, -1, 3));
}

static const dd_test_case tab_bar_cases[] = {
	{"close_index_moves_selection_to_neighbour_or_none", close_index_moves_selection_to_neighbour_or_none},
	{"step_index_wraps_around_tab_count", step_index_wraps_around_tab_count},
};

const dd_test_suite fd_tab_bar_suite = {
	"tab_bar",
	tab_bar_cases,
	sizeof tab_bar_cases / sizeof tab_bar_cases[0],
};
