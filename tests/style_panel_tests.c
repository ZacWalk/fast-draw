#include "dd_test.h"
#include "fd_app.h"

#include "libdesktop/sys/sync.h"

#include <string.h>

static sys_mutex sp_tally_lock;

static void sp_lock(void* ctx)
{
	sys_mutex_lock_exclusive((sys_mutex*)ctx);
}

static void sp_unlock(void* ctx)
{
	sys_mutex_unlock_exclusive((sys_mutex*)ctx);
}

static void pump_until_drawn(void)
{
	for (int i = 0; i < 60; ++i)
	{
		pf_window_info info;
		memset(&info, 0, sizeof info);
		if (pf_window_get(FDA_WINDOW, &info) == DD_OK && info.frames > 0)
		{
			break;
		}
		if (!pf_pump(10))
		{
			break;
		}
	}
}

static const ui_snapshot_node* find_node_named(const ui_snapshot* snap, const char* name)
{
	const ui_snapshot_node_list nodes = ui_snapshot_nodes(snap);
	const dd_string target = dd_string_cstr(name);
	for (size_t i = 0; i < nodes.len; ++i)
	{
		if (dd_string_eq(ui_snapshot_string(snap, nodes.p[i].name), target))
		{
			return &nodes.p[i];
		}
	}
	return NULL;
}

static void style_change_updates_only_named_controls(dd_test* t)
{
	fd_style style = fd_style_default();
	const fd_colour orig_fill = style.fill;
	const fd_colour orig_line = style.line;

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FILLED, 0, 0.0));
	DD_EXPECT(t, !style.has_fill);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_STROKED, 0, 0.0));
	DD_EXPECT(t, !style.has_line);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_START_ARROW, 1, 0.0));
	DD_EXPECT(t, style.start_arrow);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_END_ARROW, 1, 0.0));
	DD_EXPECT(t, style.end_arrow);
	DD_EXPECT_EQ_U64(t, orig_fill, style.fill);
	DD_EXPECT_EQ_U64(t, orig_line, style.line);

	DD_EXPECT(t, !fda_style_change(&style, FDA_ID_SHAPES_HEADING, 1, 1.0));
	DD_EXPECT(t, !fda_style_change(&style, FDA_ID_TOOL_FIRST, 1, 1.0));
}

static void style_change_sets_down_and_right_gradient_and_clamps_limits(dd_test* t)
{
	fd_style style = fd_style_default();
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_DIRECTION, (int64_t)FDA_ID_DIRECTION_RIGHT, 0.0));
	DD_EXPECT(t, style.gradient);
	DD_EXPECT(t, style.direction == FD_GRADIENT_RIGHT);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_DIRECTION, (int64_t)FDA_ID_DIRECTION_DOWN, 0.0));
	DD_EXPECT(t, style.gradient);
	DD_EXPECT(t, style.direction == FD_GRADIENT_DOWN);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_WIDTH, 0, 0.0));
	DD_EXPECT_EQ_I64(t, 1, style.line_width);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_WIDTH, 0, 100.0));
	DD_EXPECT_EQ_I64(t, 50, style.line_width);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_WIDTH, 0, 7.6));
	DD_EXPECT_EQ_I64(t, 8, style.line_width);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FONT_SIZE, 0, 2.0));
	DD_EXPECT_EQ_I64(t, 6, style.font_size);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FONT_SIZE, 0, 120.0));
	DD_EXPECT_EQ_I64(t, 72, style.font_size);
	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FONT_SIZE, 0, 18.4));
	DD_EXPECT_EQ_I64(t, 18, style.font_size);
}

static void picking_a_colour_turns_on_its_stroke_or_fill(dd_test* t)
{
	fd_style style = fd_style_default();
	style.has_fill = false;
	style.gradient = false;
	style.has_line = false;

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FILL_COLOUR, (int64_t)fda_ui_colour(fd_rgb(0x1B, 0x7A, 0xD1)), 0.0));
	DD_EXPECT(t, style.has_fill);
	DD_EXPECT_EQ_U64(t, fd_rgb(0x1B, 0x7A, 0xD1), style.fill);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_FILL_END, (int64_t)fda_ui_colour(fd_rgb(0x22, 0x44, 0x66)), 0.0));
	DD_EXPECT(t, style.gradient);
	DD_EXPECT_EQ_U64(t, fd_rgb(0x22, 0x44, 0x66), style.fill_end);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_LINE_COLOUR, (int64_t)fda_ui_colour(fd_rgb(0x33, 0x55, 0x77)), 0.0));
	DD_EXPECT(t, style.has_line);
	DD_EXPECT_EQ_U64(t, fd_rgb(0x33, 0x55, 0x77), style.line);

	DD_EXPECT(t, fda_style_change(&style, FDA_ID_TEXT_COLOUR, (int64_t)fda_ui_colour(fd_rgb(0x88, 0x99, 0xAA)), 0.0));
	DD_EXPECT_EQ_U64(t, fd_rgb(0x88, 0x99, 0xAA), style.text_colour);
}

static void colour_conversion_round_trips_between_fd_and_ui(dd_test* t)
{
	const fd_colour sample = fd_rgb(0x12, 0x34, 0x56);
	const ui_color ui_c = fda_ui_colour(sample);
	DD_EXPECT_EQ_U64(t, 0xFF563412u, ui_c);
	DD_EXPECT_EQ_U64(t, sample, fda_fd_colour(ui_c));

	DD_EXPECT_EQ_U64(t, 0xFF000000u, fda_ui_colour(0));
	DD_EXPECT_EQ_U64(t, 0xFFFFFFFFu, fda_ui_colour(fd_rgb(0xFF, 0xFF, 0xFF)));
}

static void sidebar_controls_fit_and_list_every_tool_in_offscreen_window(dd_test* t)
{
	t->tally.lock = sp_lock;
	t->tally.unlock = sp_unlock;
	t->tally.lock_ctx = &sp_tally_lock;

	const dd_string prog = dd_string_cstr("fast-draw");
	pf_config config = fda_config(t->alloc, dd_view_string_make(&prog, 1), true);
	pf_app callbacks = fda_callbacks();
	if (!DD_EXPECT_OK(t, pf_begin(&config, &callbacks)))
	{
		t->tally.lock = NULL;
		t->tally.unlock = NULL;
		t->tally.lock_ctx = NULL;
		return;
	}
	pump_until_drawn();

	ui_window* w = pf_window_ui(FDA_WINDOW);
	pf_window_info info;
	memset(&info, 0, sizeof info);
	if (DD_EXPECT(t, w != NULL) && DD_EXPECT_OK(t, pf_window_get(FDA_WINDOW, &info)))
	{
		dd_pack pack = dd_pack_alloc(t->alloc);
		const ui_snapshot* snap = NULL;
		if (DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
		{
			const ui_snapshot_node* select_btn = find_node_named(snap, "Select");
			const ui_snapshot_node* arrow_btn = find_node_named(snap, "Arrow");
			const ui_snapshot_node* fill_well = find_node_named(snap, "Fill colour");
			const ui_snapshot_node* size_num = find_node_named(snap, "Text size");
			DD_EXPECT(t, select_btn != NULL && (select_btn->state & UI_STATE_CHECKED) != 0);
			DD_EXPECT(t, arrow_btn != NULL);
			DD_EXPECT(t, fill_well != NULL);
			DD_EXPECT(t, size_num != NULL && (size_num->state & UI_STATE_OFFSCREEN) == 0 &&
			                 size_num->y + size_num->height <= info.size.height);
			dd_block_free(&snap->block, t->alloc);
		}
	}

	(void)pf_end();
	t->tally.lock = NULL;
	t->tally.unlock = NULL;
	t->tally.lock_ctx = NULL;
}

static const dd_test_case style_panel_cases[] = {
	{"style_change_updates_only_named_controls", style_change_updates_only_named_controls},
	{"style_change_sets_down_and_right_gradient_and_clamps_limits",
     style_change_sets_down_and_right_gradient_and_clamps_limits},
	{"picking_a_colour_turns_on_its_stroke_or_fill", picking_a_colour_turns_on_its_stroke_or_fill},
	{"colour_conversion_round_trips_between_fd_and_ui", colour_conversion_round_trips_between_fd_and_ui},
	{"sidebar_controls_fit_and_list_every_tool_in_offscreen_window",
     sidebar_controls_fit_and_list_every_tool_in_offscreen_window},
};

const dd_test_suite fd_style_panel_suite = {
	"style_panel",
	style_panel_cases,
	sizeof style_panel_cases / sizeof style_panel_cases[0],
};
