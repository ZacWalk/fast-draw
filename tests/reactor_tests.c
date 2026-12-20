#include "dd_test.h"
#include "fd_app.h"
#include "fd_test_temp.h"

#include "libdesktop/sys/sync.h"
#include <stdio.h>
#include <string.h>

static sys_mutex reactor_tally_lock;

static void reactor_lock(void* ctx)
{
	sys_mutex_lock_exclusive((sys_mutex*)ctx);
}

static void reactor_unlock(void* ctx)
{
	sys_mutex_unlock_exclusive((sys_mutex*)ctx);
}

static bool begin_headless(dd_test* t)
{
	t->tally.lock = reactor_lock;
	t->tally.unlock = reactor_unlock;
	t->tally.lock_ctx = &reactor_tally_lock;

	const dd_string prog = dd_string_cstr("fast-draw");
	const pf_config config = fda_config(t->alloc, dd_view_string_make(&prog, 1), true);
	const pf_app callbacks = fda_callbacks();
	if (!DD_EXPECT_OK(t, pf_begin(&config, &callbacks)))
	{
		t->tally.lock = NULL;
		t->tally.unlock = NULL;
		t->tally.lock_ctx = NULL;
		return false;
	}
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
	return true;
}

static void end_headless(dd_test* t)
{
	(void)pf_end();
	t->tally.lock = NULL;
	t->tally.unlock = NULL;
	t->tally.lock_ctx = NULL;
}

static const ui_snapshot_node* find_node(const ui_snapshot* snap, uint32_t role, const char* name)
{
	const ui_snapshot_node_list nodes = ui_snapshot_nodes(snap);
	const dd_string target = dd_string_cstr(name);
	for (size_t i = 0; i < nodes.len; ++i)
	{
		const ui_snapshot_node* n = &nodes.p[i];
		if ((role == 0 || n->role == role) && (name == NULL || dd_string_eq(ui_snapshot_string(snap, n->name), target)))
		{
			return n;
		}
	}
	return NULL;
}

static void pointer_with_mods(pf_input_kind kind, ld_point at, uint16_t mods)
{
	pf_input in;
	memset(&in, 0, sizeof in);
	in.kind = (uint8_t)kind;
	in.at = at;
	in.mods = mods;
	if (kind == PF_IN_POINTER_DOWN || kind == PF_IN_POINTER_UP)
	{
		in.button = (uint8_t)PF_BUTTON_LEFT;
		in.clicks = 1;
	}
	(void)pf_window_input(FDA_WINDOW, &in, NULL);
}

static void pointer_pixel(pf_input_kind kind, ld_point at)
{
	pointer_with_mods(kind, at, 0);
}

static void click_pixel(ld_point at)
{
	pointer_pixel(PF_IN_POINTER_DOWN, at);
	pointer_pixel(PF_IN_POINTER_UP, at);
}

static void press_key_with_mods(uint16_t key, uint16_t mods)
{
	pf_input in;
	memset(&in, 0, sizeof in);
	in.kind = (uint8_t)PF_IN_KEY_DOWN;
	in.key = key;
	in.mods = mods;
	(void)pf_window_input(FDA_WINDOW, &in, NULL);
	in.kind = (uint8_t)PF_IN_KEY_UP;
	(void)pf_window_input(FDA_WINDOW, &in, NULL);
}

static void press_key(uint16_t key)
{
	press_key_with_mods(key, 0);
}

static void window_shows_views_and_routes_tool_and_canvas_input(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (DD_EXPECT(t, w != NULL))
	{
		dd_pack pack = dd_pack_alloc(t->alloc);
		const ui_snapshot* snap = NULL;
		if (DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
		{
			const ui_snapshot_node* tab = find_node(snap, UI_ROLE_TAB, "Untitled 1");
			const ui_snapshot_node* shapes = find_node(snap, UI_ROLE_HEADING, "Shapes");
			const ui_snapshot_node* rect_tile = find_node(snap, UI_ROLE_CANVAS, "Rectangle");
			const ui_snapshot_node* canvas = find_node(snap, UI_ROLE_CANVAS, "Drawing");
			DD_EXPECT(t, tab != NULL);
			DD_EXPECT(t, shapes != NULL);
			DD_EXPECT(t, rect_tile != NULL);
			DD_EXPECT(t, canvas != NULL);

			if (rect_tile != NULL && canvas != NULL)
			{
				ui_action act;
				memset(&act, 0, sizeof act);
				act.kind = UI_DO_PRESS;
				act.via = UI_VIA_TEST;
				act.view = rect_tile->view;
				act.id = rect_tile->id;
				DD_EXPECT_OK(t, ui_window_act(w, &act));

				const ld_point centre = {canvas->x + canvas->width / 2, canvas->y + canvas->height / 2};
				click_pixel(centre);
				(void)pf_pump(10);

				const fd_view* v = fda_active_view(a);
				DD_EXPECT(t, v != NULL && v->doc->count == 1);
				if (v != NULL && v->doc->count == 1)
				{
					DD_EXPECT(t, v->doc->objects[0].kind == FD_SHAPE_RECTANGLE);
				}
			}
			dd_block_free(&snap->block, t->alloc);
		}
	}
	end_headless(t);
}

static void palette_drag_places_one_shape_at_the_canvas_drop(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	dd_pack pack = dd_pack_alloc(t->alloc);
	const ui_snapshot* snap = NULL;
	if (DD_EXPECT(t, w != NULL && v != NULL) && DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
	{
		const ui_snapshot_node* tile = find_node(snap, UI_ROLE_CANVAS, "Ellipse");
		const ui_snapshot_node* canvas = find_node(snap, UI_ROLE_CANVAS, "Drawing");
		if (DD_EXPECT(t, tile != NULL && canvas != NULL))
		{
			const ld_point start = {tile->x + tile->width / 2, tile->y + tile->height / 2};
			ld_point local = {canvas->width * 3 / 5, canvas->height * 2 / 5};
			ld_point raw = fd_view_to_doc(v, local);
			if (raw.x % FD_MINOR_GRID == 0 && raw.y % FD_MINOR_GRID == 0)
			{
				local.x += 3;
				raw = fd_view_to_doc(v, local);
			}
			const ld_point drop = {canvas->x + local.x, canvas->y + local.y};
			const ld_point outside = {start.x, canvas->y + canvas->height + 10};
			const ld_point expected = fd_view_snap(v, fd_view_to_doc(v, local));

			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, outside);
			pointer_pixel(PF_IN_POINTER_UP, outside);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);

			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, drop);
			pointer_pixel(PF_IN_CAPTURE_LOST, drop);
			pointer_pixel(PF_IN_POINTER_UP, drop);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);

			DD_EXPECT(t, raw.x != expected.x || raw.y != expected.y);
			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, drop);
			pointer_with_mods(PF_IN_POINTER_UP, drop, (uint16_t)PF_MOD_ALT);
			if (DD_EXPECT_EQ_U64(t, 1, v->doc->count))
			{
				const ld_rect bounds = v->doc->objects[0].position;
				DD_EXPECT_EQ_I64(t, raw.x, (bounds.left + bounds.right) / 2);
				DD_EXPECT_EQ_I64(t, raw.y, (bounds.top + bounds.bottom) / 2);
			}
			DD_EXPECT(t, fd_view_command(v, FD_CMD_EDIT_UNDO));

			/* The canvas' last modifiers must not affect a normal palette drop. */
			pointer_with_mods(PF_IN_POINTER_MOVE, drop, (uint16_t)PF_MOD_ALT);
			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, drop);
			press_key(PF_KEY_ESCAPE);
			pointer_pixel(PF_IN_POINTER_UP, drop);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);

			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, drop);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);
			pointer_pixel(PF_IN_POINTER_UP, drop);
			if (DD_EXPECT_EQ_U64(t, 1, v->doc->count))
			{
				const fd_object* o = &v->doc->objects[0];
				DD_EXPECT(t, o->kind == FD_SHAPE_ELLIPSE);
				DD_EXPECT(t, fd_view_primary(v) == o);
				DD_EXPECT_EQ_I64(t, expected.x, (o->position.left + o->position.right) / 2);
				DD_EXPECT_EQ_I64(t, expected.y, (o->position.top + o->position.bottom) / 2);
				DD_EXPECT_EQ_I64(t, FD_DEFAULT_WIDTH, o->position.right - o->position.left);
				DD_EXPECT_EQ_I64(t, FD_DEFAULT_HEIGHT, o->position.top - o->position.bottom);
			}
			DD_EXPECT(t, v->tool.kind == FD_TOOL_SELECT);
			DD_EXPECT(t, fd_view_command(v, FD_CMD_EDIT_UNDO));
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);

			click_pixel(start);
			DD_EXPECT(t, v->tool.kind == FD_TOOL_SHAPE && v->tool.shape == FD_SHAPE_ELLIPSE);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);

			DD_EXPECT(t, ui_focus(&a->sidebar.view, FDA_ID_SHAPE_FIRST + FD_SHAPE_ARROW));
			press_key(PF_KEY_ENTER);
			DD_EXPECT(t, v->tool.kind == FD_TOOL_SHAPE && v->tool.shape == FD_SHAPE_ARROW);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);
		}
		dd_block_free(&snap->block, t->alloc);
	}
	end_headless(t);
}

static void compact_sidebar_scrolls_and_tiles_still_drop(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		DD_EXPECT_OK(t, pf_window_set_size(FDA_WINDOW, (ld_size){1000, 390}));
		(void)pf_pump(10);
		(void)pf_pump(10);

		const ui_scroller* scroll = &a->sidebar.scroll.scroll;
		DD_EXPECT(t, scroll->content.height > scroll->viewport.height);
		DD_EXPECT(t, scroll->content.width <= scroll->viewport.width);
		for (uint32_t i = 0; i < FD_SHAPE_COUNT; ++i)
		{
			const ld_rectf tile = a->sidebar.shapes[i].control.bounds;
			DD_EXPECT(t, tile.width > 0.0f && tile.x >= 0.0f && tile.x + tile.width <= a->sidebar.view.bounds.width);
		}
		DD_EXPECT(t, a->canvas.view.bounds.x == a->sidebar.view.bounds.x + a->sidebar.view.bounds.width);
		DD_EXPECT(t, a->sidebar.scroll.scroll.offset.y == 0.0f);
		DD_EXPECT(t, a->sidebar.font_size.control.bounds.y >= a->sidebar.view.bounds.height);
		pf_input wheel = {.kind = PF_IN_WHEEL, .at = {40, 100}, .dy = -1000};
		DD_EXPECT_OK(t, pf_window_input(FDA_WINDOW, &wheel, NULL));
		(void)pf_pump(10);
		DD_EXPECT(t, a->sidebar.scroll.scroll.offset.y > 0.0f);
		const ld_rectf size = a->sidebar.font_size.control.bounds;
		DD_EXPECT(t, size.y >= 0.0f && size.y + size.height <= a->sidebar.view.bounds.height);

		DD_EXPECT(t, ui_focus(&a->sidebar.view, FDA_ID_SHAPE_FIRST + FD_SHAPE_ARROW));
		(void)pf_pump(10);
		DD_EXPECT(t, a->sidebar.scroll.scroll.offset.y > 0.0f);
		dd_pack pack = dd_pack_alloc(t->alloc);
		const ui_snapshot* snap = NULL;
		if (DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
		{
			const ui_snapshot_node* tile = find_node(snap, UI_ROLE_CANVAS, "Arrow");
			const ui_snapshot_node* canvas = find_node(snap, UI_ROLE_CANVAS, "Drawing");
			if (DD_EXPECT(t, tile != NULL && (tile->state & UI_STATE_OFFSCREEN) == 0 && canvas != NULL))
			{
				const ld_point start = {tile->x + tile->width / 2, tile->y + tile->height / 2};
				const ld_point local = {canvas->width / 2, canvas->height / 2};
				const ld_point drop = {canvas->x + local.x, canvas->y + local.y};
				const ld_point expected = fd_view_snap(v, fd_view_to_doc(v, local));
				pointer_pixel(PF_IN_POINTER_DOWN, start);
				pointer_pixel(PF_IN_POINTER_MOVE, drop);
				pointer_pixel(PF_IN_POINTER_UP, drop);
				if (DD_EXPECT_EQ_U64(t, 1, v->doc->count))
				{
					const fd_object* o = &v->doc->objects[0];
					DD_EXPECT(t, o->kind == FD_SHAPE_ARROW);
					DD_EXPECT_EQ_I64(t, expected.x, (o->position.left + o->position.right) / 2);
					DD_EXPECT_EQ_I64(t, expected.y, (o->position.top + o->position.bottom) / 2);
				}
			}
			dd_block_free(&snap->block, t->alloc);
		}
	}
	end_headless(t);
}

static void canvas_capture_loss_rolls_back_without_losing_history(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, v != NULL))
	{
		const ld_rectf canvas = a->canvas.view.bounds;
		const float scale = a->canvas.view.scale;
		const ld_point start = {(int32_t)((canvas.x + canvas.width * 0.5f) * scale),
		                        (int32_t)((canvas.y + canvas.height * 0.5f) * scale)};
		const ld_point moved = {start.x + 80, start.y + 40};
		fd_view_set_tool(v, (fd_tool){FD_TOOL_SHAPE, FD_SHAPE_RECTANGLE});
		click_pixel(start);
		if (DD_EXPECT_EQ_U64(t, 1, v->doc->count))
		{
			const ld_rect original = v->doc->objects[0].position;
			fd_document_mark_saved(v->doc, v->doc->state);
			pointer_pixel(PF_IN_POINTER_DOWN, start);
			pointer_pixel(PF_IN_POINTER_MOVE, moved);
			DD_EXPECT(t, !fd_rect_equal(original, v->doc->objects[0].position));
			pointer_pixel(PF_IN_CAPTURE_LOST, moved);
			pointer_pixel(PF_IN_POINTER_UP, moved);
			DD_EXPECT(t, fd_rect_equal(original, v->doc->objects[0].position) && !fd_document_modified(v->doc));
			DD_EXPECT(t, !v->captured && v->drag == FD_DRAG_NONE && v->doc->change_depth == 0);
			DD_EXPECT(t, fd_view_primary(v) == &v->doc->objects[0]);

			press_key_with_mods('Z', (uint16_t)PF_MOD_CTRL);
			DD_EXPECT_EQ_U64(t, 0, v->doc->count);
			fd_view_set_tool(v, (fd_tool){FD_TOOL_SHAPE, FD_SHAPE_ELLIPSE});
			pointer_pixel(PF_IN_POINTER_DOWN, start);
			DD_EXPECT_EQ_U64(t, 1, v->doc->count);
			pointer_pixel(PF_IN_CAPTURE_LOST, start);
			pointer_pixel(PF_IN_POINTER_UP, start);
			DD_EXPECT(t, v->selection_count == 0 && v->doc->count == 0 && v->doc->change_depth == 0);
			DD_EXPECT(t, fd_document_can_redo(v->doc));
			click_pixel(moved);
			DD_EXPECT(t, v->doc->count == 1 && v->doc->objects[0].kind == FD_SHAPE_ELLIPSE);
			DD_EXPECT(t, !fd_document_can_redo(v->doc));
		}
	}
	end_headless(t);
}

static void tab_traverses_the_canvas_and_commits_label_edits(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		DD_EXPECT(t, ui_window_focus(w) == &a->canvas.view);
		press_key(PF_KEY_TAB);
		DD_EXPECT(t, ui_window_focus(w) != NULL && ui_window_focus(w) != &a->canvas.view);
		press_key_with_mods(PF_KEY_TAB, (uint16_t)PF_MOD_SHIFT);
		DD_EXPECT(t, ui_window_focus(w) == &a->canvas.view);

		fd_view_create_at(v, FD_SHAPE_RECTANGLE, (ld_point){100, 100}, 0);
		fd_view_set_label(v, dd_string_cstr("abc"));
		fda_refresh(a);
		press_key(PF_KEY_F1 + 1);
		DD_EXPECT(t, v->editing != 0);
		press_key(PF_KEY_HOME);
		press_key(PF_KEY_DELETE);
		const fd_object* o = fd_view_primary(v);
		DD_EXPECT(t, o != NULL && dd_string_eq(fd_object_text(o), dd_string_cstr("bc")));
		press_key_with_mods(PF_KEY_TAB, (uint16_t)PF_MOD_SHIFT);
		DD_EXPECT(t, ui_window_focus(w) != NULL && ui_window_focus(w) != &a->canvas.view);
		DD_EXPECT(t, v->editing == 0 && v->doc->change_depth == 0);
		press_key(PF_KEY_TAB);
		DD_EXPECT(t, ui_window_focus(w) == &a->canvas.view);
		press_key_with_mods('Z', (uint16_t)PF_MOD_CTRL);
		o = fd_view_primary(v);
		DD_EXPECT(t, o != NULL && dd_string_eq(fd_object_text(o), dd_string_cstr("abc")));
		press_key(PF_KEY_DELETE);
		DD_EXPECT_EQ_U64(t, 0, v->doc->count);

		fd_view* next = fda_new_document(a);
		DD_EXPECT(t, next != NULL && fda_active_view(a) == next);
		press_key_with_mods(PF_KEY_TAB, (uint16_t)PF_MOD_CTRL);
		DD_EXPECT(t, fda_active_view(a) == v);
	}
	end_headless(t);
}

static void context_menu_opens_on_canvas_with_cut_copy_paste(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (DD_EXPECT(t, w != NULL))
	{
		dd_pack pack = dd_pack_alloc(t->alloc);
		const ui_snapshot* snap = NULL;
		if (DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
		{
			const ui_snapshot_node* canvas = find_node(snap, UI_ROLE_CANVAS, "Drawing");
			DD_EXPECT(t, canvas != NULL);
			if (canvas != NULL)
			{
				ui_action act;
				memset(&act, 0, sizeof act);
				act.kind = UI_DO_CONTEXT;
				act.via = UI_VIA_TEST;
				act.view = canvas->view;
				act.id = canvas->id;
				DD_EXPECT_OK(t, ui_window_act(w, &act));
				(void)pf_pump(10);

				dd_pack menu_pack = dd_pack_alloc(t->alloc);
				const ui_snapshot* menu_snap = NULL;
				if (DD_EXPECT_OK(t, ui_window_snapshot(w, &menu_pack, &menu_snap)) && menu_snap != NULL)
				{
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Cut") != NULL);
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Copy") != NULL);
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Paste") != NULL);
					dd_block_free(&menu_snap->block, t->alloc);
				}
			}
			dd_block_free(&snap->block, t->alloc);
		}
	}
	end_headless(t);
}

static void right_click_on_canvas_opens_context_menu(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (DD_EXPECT(t, w != NULL))
	{
		dd_pack pack = dd_pack_alloc(t->alloc);
		const ui_snapshot* snap = NULL;
		if (DD_EXPECT_OK(t, ui_window_snapshot(w, &pack, &snap)) && snap != NULL)
		{
			const ui_snapshot_node* canvas = find_node(snap, UI_ROLE_CANVAS, "Drawing");
			DD_EXPECT(t, canvas != NULL);
			if (canvas != NULL)
			{
				const ld_point centre = {canvas->x + canvas->width / 2, canvas->y + canvas->height / 2};
				pf_input in;
				memset(&in, 0, sizeof in);
				in.kind = (uint8_t)PF_IN_POINTER_DOWN;
				in.button = (uint8_t)PF_BUTTON_RIGHT;
				in.clicks = 1;
				in.at = centre;
				(void)pf_window_input(FDA_WINDOW, &in, NULL);
				in.kind = (uint8_t)PF_IN_POINTER_UP;
				(void)pf_window_input(FDA_WINDOW, &in, NULL);
				(void)pf_pump(10);

				dd_pack menu_pack = dd_pack_alloc(t->alloc);
				const ui_snapshot* menu_snap = NULL;
				if (DD_EXPECT_OK(t, ui_window_snapshot(w, &menu_pack, &menu_snap)) && menu_snap != NULL)
				{
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Cut") != NULL);
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Copy") != NULL);
					DD_EXPECT(t, find_node(menu_snap, UI_ROLE_MENU_ITEM, "Paste") != NULL);
					dd_block_free(&menu_snap->block, t->alloc);
				}
			}
			dd_block_free(&snap->block, t->alloc);
		}
	}
	end_headless(t);
}

static void expect_dialog_spacing(dd_test* t, const ui_view* dialog, ld_rectf text, ld_rectf last_button)
{
	DD_EXPECT(t, text.x >= 18.0f && text.y >= 18.0f);
	DD_EXPECT(t, dialog->bounds.width - text.x - text.width >= 18.0f);
	DD_EXPECT(t, last_button.y - text.y - text.height >= 12.0f);
	DD_EXPECT(t, dialog->bounds.width - last_button.x - last_button.width >= 18.0f);
	DD_EXPECT(t, dialog->bounds.height - last_button.y - last_button.height >= 18.0f);
}

static void message_and_save_prompt_keep_content_away_from_edges(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_APP_ABOUT, 0, UI_VIA_TEST));
		(void)pf_pump(10);
		if (DD_EXPECT(t, ui_view_shown(&a->message.view)))
		{
			expect_dialog_spacing(t, &a->message.view, a->message.text.control.bounds, a->message.ok.control.bounds);
			ui_view_close(&a->message.view);
		}

		fd_document_begin_change(v->doc);
		fd_document_set_paper(v->doc, fd_rgb(240, 240, 240));
		fd_document_commit_change(v->doc);
		/* A tab close reaches the same prompt as Exit, without a window activation or clipboard refresh. */
		a->headless = false;
		const dd_status status = ui_command_run(w, FD_CMD_FILE_CLOSE, 0, UI_VIA_TEST);
		a->headless = true;
		DD_EXPECT_OK(t, status);
		(void)pf_pump(10);
		if (DD_EXPECT(t, ui_view_shown(&a->prompt.view)))
		{
			expect_dialog_spacing(t, &a->prompt.view, a->prompt.text.control.bounds, a->prompt.cancel.control.bounds);
			press_key(PF_KEY_ESCAPE);
			DD_EXPECT(t, !ui_view_shown(&a->prompt.view) && a->closing == FDA_CLOSING_NONE);
			DD_EXPECT(t, fda_active_view(a) == v && fd_document_modified(v->doc));
		}
	}
	end_headless(t);
}

static void about_names_the_version_the_agent_serves(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (DD_EXPECT(t, w != NULL))
	{
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_APP_ABOUT, 0, UI_VIA_TEST));
		(void)pf_pump(10);
		if (DD_EXPECT(t, ui_view_shown(&a->message.view)))
		{
			const dd_string version = fda_agent_tables()->version;
			char expected[64];
			(void)snprintf(expected, sizeof expected, "fast-draw %.*s\n", (int)version.len, (const char*)version.p);
			DD_EXPECT(t, version.len != 0 && strncmp(a->message.text_buf, expected, strlen(expected)) == 0);
			ui_view_close(&a->message.view);
		}
	}
	end_headless(t);
}

static bool prompt_is_for(dd_test* t, const fda_app* a, uint32_t tab)
{
	return DD_EXPECT(t, ui_view_shown(&a->prompt.view) && a->closing_key == a->keys[tab]);
}

/* Pumps until every file job asked for is done and applied. */
static bool settle(dd_test* t, fda_app* a)
{
	for (int i = 0; i < 500 && fda_jobs_pending(&a->jobs) != 0; ++i)
	{
		(void)pf_pump(10);
	}
	return DD_EXPECT(t, fda_jobs_pending(&a->jobs) == 0);
}

/* An edit, as the paper dialog makes it: one Undo takes it back. */
static void paint_paper(fd_document* d, fd_colour colour)
{
	fd_document_begin_change(d);
	fd_document_set_paper(d, colour);
	fd_document_commit_change(d);
}

static void discard_prompt(dd_test* t, fda_app* a)
{
	if (DD_EXPECT(t, ui_focus(&a->prompt.view, FDA_ID_PROMPT_DISCARD)))
	{
		press_key(PF_KEY_SPACE);
	}
}

static void window_exit_prompts_each_dirty_tab_and_cancellation_keeps_them_dirty(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* first = fda_active_view(a);
	fd_view* second = fda_new_document(a);
	if (DD_EXPECT(t, w != NULL && first != NULL && second != NULL))
	{
		fd_document_set_paper(first->doc, fd_rgb(240, 240, 240));
		fd_document_set_paper(second->doc, fd_rgb(250, 250, 250));
		fda_refresh(a);
		a->headless = false; /* Allow prompts in the offscreen window. */
		for (int attempt = 0; attempt < 2; ++attempt)
		{
			DD_EXPECT(t, !ui_window_may_close(w));
			if (!prompt_is_for(t, a, 0))
			{
				break;
			}
			discard_prompt(t, a);
			if (!prompt_is_for(t, a, 1))
			{
				break;
			}
			DD_EXPECT(t, fd_document_modified(first->doc) && fd_document_modified(second->doc));
			if (attempt == 0)
			{
				const ui_input title_bar_close = {.kind = UI_IN_CLOSED, .surface = a->prompt.view.surface};
				DD_EXPECT(t, ui_window_input(w, &title_bar_close));
				DD_EXPECT(t, !ui_view_shown(&a->prompt.view) && a->closing == FDA_CLOSING_NONE);
				DD_EXPECT(t, pf_window_exists(FDA_WINDOW) && a->count == 2);
				DD_EXPECT(t, fd_document_modified(first->doc) && fd_document_modified(second->doc));
			}
			else
			{
				discard_prompt(t, a);
				DD_EXPECT(t, !pf_window_exists(FDA_WINDOW));
			}
		}
		a->headless = true;
	}
	end_headless(t);
}

static void close_can_be_retried_when_save_as_does_not_start(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		fd_document_set_paper(v->doc, fd_rgb(240, 240, 240));
		a->headless = false;
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_CLOSE, 0, UI_VIA_TEST));
		a->headless = true; /* The offscreen test cannot open a native Save As dialog. */
		if (prompt_is_for(t, a, 0))
		{
			if (DD_EXPECT(t, ui_focus(&a->prompt.view, FDA_ID_PROMPT_SAVE)))
			{
				press_key(PF_KEY_SPACE);
			}
			(void)pf_pump(10);
			(void)pf_pump(10);
			DD_EXPECT(t, a->closing == FDA_CLOSING_NONE && fda_active_view(a) == v && fd_document_modified(v->doc));
			a->headless = false;
			DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_CLOSE, 0, UI_VIA_TEST));
			a->headless = true;
			if (prompt_is_for(t, a, 0))
			{
				press_key(PF_KEY_ESCAPE);
				DD_EXPECT(t, !ui_view_shown(&a->prompt.view) && a->closing == FDA_CLOSING_NONE);
			}
		}
	}
	end_headless(t);
}

static void a_stale_close_answer_ends_the_close(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		fd_document_set_paper(v->doc, fd_rgb(240, 240, 240));
		a->headless = false;
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_CLOSE, 0, UI_VIA_TEST));
		a->headless = true;
		if (prompt_is_for(t, a, 0) && DD_EXPECT(t, ui_focus(&a->prompt.view, FDA_ID_PROMPT_SAVE)))
		{
			/* The close's posted step arrives for a canvas shown afresh since it was posted. */
			press_key(PF_KEY_SPACE);
			a->canvas.view.generation += 1;
			(void)pf_pump(10);
			(void)pf_pump(10);
			a->canvas.view.generation -= 1;
			DD_EXPECT(t, a->closing == FDA_CLOSING_NONE && fda_active_view(a) == v && fd_document_modified(v->doc));
			a->headless = false;
			DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_CLOSE, 0, UI_VIA_TEST));
			a->headless = true;
			if (prompt_is_for(t, a, 0))
			{
				press_key(PF_KEY_ESCAPE);
				DD_EXPECT(t, !ui_view_shown(&a->prompt.view) && a->closing == FDA_CLOSING_NONE);
			}
		}
	}
	end_headless(t);
}

static void the_paper_dialog_leaves_a_file_dialog_its_tab(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* first = fda_active_view(a);
	fd_view* second = fda_new_document(a);
	if (DD_EXPECT(t, w != NULL && first != NULL && second != NULL && fda_active_view(a) == second))
	{
		/* A Save As for the first tab waits on its file dialog, which no test shows. */
		a->dialog_key = a->keys[0];
		const fd_colour paper = first->doc->paper;
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_VIEW_PAPER_COLOUR, 0, UI_VIA_TEST));
		if (DD_EXPECT(t, ui_view_shown(&a->paper.view)) && DD_EXPECT(t, ui_focus(&a->paper.view, FDA_ID_PAPER_OK)))
		{
			a->paper.colour.value = fda_ui_colour(fd_rgb(10, 20, 30));
			press_key(PF_KEY_SPACE);
			DD_EXPECT(t, !ui_view_shown(&a->paper.view));
			DD_EXPECT(t, second->doc->paper == fd_rgb(10, 20, 30) && first->doc->paper == paper);
		}
		DD_EXPECT(t, a->dialog_key == a->keys[0]);
	}
	end_headless(t);
}

static void saving_a_named_drawing_continues_exit(dd_test* t)
{
	fd_test_temp temp;
	if (!fd_test_temp_init(t, &temp))
	{
		return;
	}
	if (begin_headless(t))
	{
		fda_app* a = fda_app_get();
		ui_window* w = pf_window_ui(FDA_WINDOW);
		fd_view* first = fda_active_view(a);
		fd_view* second = fda_new_document(a);
		if (DD_EXPECT(t, w != NULL && first != NULL && second != NULL))
		{
			char path_buf[FD_TEST_PATH_MAX];
			const dd_string path = fd_test_temp_path(&temp, ".fdr", path_buf);
			dd_error error = {0};
			if (DD_EXPECT_OK(t, fd_document_save(first->doc, path, &error)))
			{
				const fd_colour paper = fd_rgb(240, 240, 240);
				fd_document_set_paper(first->doc, paper);
				fd_document_set_paper(second->doc, fd_rgb(250, 250, 250));
				a->headless = false;
				DD_EXPECT(t, !ui_window_may_close(w));
				if (prompt_is_for(t, a, 0) && DD_EXPECT(t, ui_focus(&a->prompt.view, FDA_ID_PROMPT_SAVE)))
				{
					/* The exit goes on to the next drawing once the first is written. */
					press_key(PF_KEY_SPACE);
					(void)settle(t, a);
					(void)prompt_is_for(t, a, 1);
					press_key(PF_KEY_ESCAPE);
					DD_EXPECT(t,
					          !fd_document_modified(first->doc) && fd_document_modified(second->doc) && a->count == 2);
					fd_document* saved = fd_document_create(t->alloc);
					if (DD_EXPECT(t, saved != NULL))
					{
						DD_EXPECT_OK(t, fd_document_load(saved, path, &error));
						DD_EXPECT(t, saved->paper == paper);
						fd_document_destroy(saved);
					}
				}
				a->headless = true;
			}
		}
		end_headless(t);
	}
	fd_test_temp_cleanup(&temp);
}

static void opening_past_the_last_tab_is_refused_before_reading(dd_test* t)
{
	fd_test_temp temp;
	if (!fd_test_temp_init(t, &temp))
	{
		return;
	}
	if (begin_headless(t))
	{
		fda_app* a = fda_app_get();
		fd_view* v = fda_active_view(a);
		char path_buf[FD_TEST_PATH_MAX];
		const dd_string path = fd_test_temp_path(&temp, ".fdr", path_buf);
		dd_error error = {0};
		if (DD_EXPECT(t, v != NULL) && DD_EXPECT_OK(t, fd_document_save(v->doc, path, &error)))
		{
			for (uint32_t i = a->count; i < (uint32_t)FDA_TABS; ++i)
			{
				(void)fda_new_document(a);
			}
			DD_EXPECT_EQ_U64(t, FDA_TABS, a->count);
			/* The caller reports the refusal: nothing is shown from inside. */
			a->headless = false;
			DD_EXPECT_STATUS(t, DD_LIMIT, fda_open_path(a, path, NULL, 0, &error));
			a->headless = true;
			DD_EXPECT(t, strstr(error.text, "no more drawings") != NULL);
			DD_EXPECT(t, !ui_view_shown(&a->message.view) && a->count == (uint32_t)FDA_TABS);
		}
		end_headless(t);
	}
	fd_test_temp_cleanup(&temp);
}

static void a_save_marks_saved_only_the_drawing_it_wrote(dd_test* t)
{
	fd_test_temp temp;
	if (!fd_test_temp_init(t, &temp))
	{
		return;
	}
	if (begin_headless(t))
	{
		fda_app* a = fda_app_get();
		ui_window* w = pf_window_ui(FDA_WINDOW);
		fd_view* v = fda_active_view(a);
		char path_buf[FD_TEST_PATH_MAX];
		const dd_string path = fd_test_temp_path(&temp, ".fdr", path_buf);
		dd_error error = {0};
		if (DD_EXPECT(t, w != NULL && v != NULL) && DD_EXPECT_OK(t, fd_document_save(v->doc, path, &error)))
		{
			/* A save writes the drawing as it was when asked for: an edit made while it is written is not saved. */
			const fd_colour written = fd_rgb(240, 240, 240);
			paint_paper(v->doc, written);
			DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_SAVE, 0, UI_VIA_TEST));
			paint_paper(v->doc, fd_rgb(10, 20, 30));
			if (settle(t, a))
			{
				DD_EXPECT(t, fd_document_modified(v->doc));
				DD_EXPECT(t, fd_document_undo(v->doc) && !fd_document_modified(v->doc));
				fd_document* saved = fd_document_create(t->alloc);
				if (DD_EXPECT(t, saved != NULL))
				{
					DD_EXPECT_OK(t, fd_document_load(saved, path, &error));
					DD_EXPECT(t, saved->paper == written);
					fd_document_destroy(saved);
				}
			}
		}
		end_headless(t);
	}
	fd_test_temp_cleanup(&temp);
}

static void a_save_asked_for_is_written_before_the_run_ends(dd_test* t)
{
	fd_test_temp temp;
	if (!fd_test_temp_init(t, &temp))
	{
		return;
	}
	char path_buf[FD_TEST_PATH_MAX];
	const dd_string path = fd_test_temp_path(&temp, ".fdr", path_buf);
	const fd_colour written = fd_rgb(240, 240, 240);
	dd_error error = {0};
	bool asked = false;
	if (begin_headless(t))
	{
		fda_app* a = fda_app_get();
		ui_window* w = pf_window_ui(FDA_WINDOW);
		fd_view* v = fda_active_view(a);
		if (DD_EXPECT(t, w != NULL && v != NULL) && DD_EXPECT_OK(t, fd_document_save(v->doc, path, &error)))
		{
			paint_paper(v->doc, written);
			asked = DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_SAVE, 0, UI_VIA_TEST));
		}
		end_headless(t);
	}
	fd_document* saved = asked ? fd_document_create(t->alloc) : NULL;
	if (saved != NULL)
	{
		DD_EXPECT_OK(t, fd_document_load(saved, path, &error));
		DD_EXPECT(t, saved->paper == written);
		fd_document_destroy(saved);
	}
	fd_test_temp_cleanup(&temp);
}

static void opening_reads_the_file_off_the_ui_thread_into_a_new_tab(dd_test* t)
{
	fd_test_temp temp;
	if (!fd_test_temp_init(t, &temp))
	{
		return;
	}
	if (begin_headless(t))
	{
		fda_app* a = fda_app_get();
		fd_view* v = fda_active_view(a);
		char path_buf[FD_TEST_PATH_MAX];
		const dd_string path = fd_test_temp_path(&temp, ".fdr", path_buf);
		char missing_buf[FD_TEST_PATH_MAX];
		const dd_string missing = fd_test_temp_path(&temp, ".fdr", missing_buf);
		const fd_colour paper = fd_rgb(240, 240, 240);
		dd_error error = {0};
		if (DD_EXPECT(t, v != NULL))
		{
			paint_paper(v->doc, paper);
		}
		if (DD_EXPECT(t, v != NULL) && DD_EXPECT_OK(t, fd_document_save(v->doc, path, &error)))
		{
			const uint32_t count = a->count;
			DD_EXPECT_OK(t, fda_open_path(a, path, NULL, 0, &error));
			/* A file that cannot be read is refused once it is tried, and leaves no tab. */
			DD_EXPECT_OK(t, fda_open_path(a, missing, NULL, 0, &error));
			if (settle(t, a))
			{
				DD_EXPECT_EQ_U64(t, count + 1, a->count);
				const fd_view* opened = fda_active_view(a);
				if (DD_EXPECT(t, opened != NULL && opened != v))
				{
					DD_EXPECT(t, dd_string_eq(fd_document_path(opened->doc), path));
					DD_EXPECT(t, opened->doc->paper == paper && !fd_document_modified(opened->doc));
				}
			}
		}
		end_headless(t);
	}
	fd_test_temp_cleanup(&temp);
}

static void printing_headless_ends_the_label_and_shows_no_dialog(dd_test* t)
{
	if (!fd_print_available())
	{
		dd_test_skip(t, "this build does not print");
		return;
	}
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, w != NULL && v != NULL))
	{
		fd_view_create_at(v, FD_SHAPE_RECTANGLE, (ld_point){100, 100}, 0);
		fd_view_begin_editing(v, v->selection[0]);
		DD_EXPECT(t, v->editing != 0);
		DD_EXPECT_OK(t, ui_command_run(w, FD_CMD_FILE_PRINT, 0, UI_VIA_TEST));
		DD_EXPECT(t, v->editing == 0 && v->doc->change_depth == 0);
		DD_EXPECT(t, !ui_view_shown(&a->message.view));
	}
	end_headless(t);
}

static void the_agent_waits_out_a_persons_drag(dd_test* t)
{
	if (!begin_headless(t))
	{
		return;
	}
	fda_app* a = fda_app_get();
	fd_view* v = fda_active_view(a);
	if (DD_EXPECT(t, v != NULL))
	{
		const ld_rectf canvas = a->canvas.view.bounds;
		const float scale = a->canvas.view.scale;
		const ld_point start = {(int32_t)((canvas.x + canvas.width * 0.5f) * scale),
		                        (int32_t)((canvas.y + canvas.height * 0.5f) * scale)};
		const ld_point moved = {start.x + 80, start.y + 40};
		DD_EXPECT(t, fda_agent_refusal(a) == NULL);
		fd_view_set_tool(v, (fd_tool){FD_TOOL_SHAPE, FD_SHAPE_RECTANGLE});
		pointer_pixel(PF_IN_POINTER_DOWN, start);
		pointer_pixel(PF_IN_POINTER_MOVE, moved);
		DD_EXPECT(t, v->captured && v->doc->change_depth != 0);
		const char* why = fda_agent_refusal(a);
		DD_EXPECT_STR(t, "The drawing is being dragged: try again when it is released.",
		              dd_string_cstr(why != NULL ? why : ""));
		pointer_pixel(PF_IN_POINTER_UP, moved);
		DD_EXPECT(t, !v->captured && v->doc->change_depth == 0 && v->doc->count == 1);
		DD_EXPECT(t, fda_agent_refusal(a) == NULL);
	}
	end_headless(t);
}

static const dd_test_case reactor_cases[] = {
	{"window_shows_views_and_routes_tool_and_canvas_input", window_shows_views_and_routes_tool_and_canvas_input},
	{"palette_drag_places_one_shape_at_the_canvas_drop", palette_drag_places_one_shape_at_the_canvas_drop},
	{"compact_sidebar_scrolls_and_tiles_still_drop", compact_sidebar_scrolls_and_tiles_still_drop},
	{"canvas_capture_loss_rolls_back_without_losing_history", canvas_capture_loss_rolls_back_without_losing_history},
	{"tab_traverses_the_canvas_and_commits_label_edits", tab_traverses_the_canvas_and_commits_label_edits},
	{"context_menu_opens_on_canvas_with_cut_copy_paste", context_menu_opens_on_canvas_with_cut_copy_paste},
	{"right_click_on_canvas_opens_context_menu", right_click_on_canvas_opens_context_menu},
	{"message_and_save_prompt_keep_content_away_from_edges", message_and_save_prompt_keep_content_away_from_edges},
	{"about_names_the_version_the_agent_serves", about_names_the_version_the_agent_serves},
	{"window_exit_prompts_each_dirty_tab_and_cancellation_keeps_them_dirty",
     window_exit_prompts_each_dirty_tab_and_cancellation_keeps_them_dirty},
	{"close_can_be_retried_when_save_as_does_not_start", close_can_be_retried_when_save_as_does_not_start},
	{"a_stale_close_answer_ends_the_close", a_stale_close_answer_ends_the_close},
	{"the_paper_dialog_leaves_a_file_dialog_its_tab", the_paper_dialog_leaves_a_file_dialog_its_tab},
	{"the_agent_waits_out_a_persons_drag", the_agent_waits_out_a_persons_drag},
	{"saving_a_named_drawing_continues_exit", saving_a_named_drawing_continues_exit},
	{"opening_past_the_last_tab_is_refused_before_reading", opening_past_the_last_tab_is_refused_before_reading},
	{"a_save_marks_saved_only_the_drawing_it_wrote", a_save_marks_saved_only_the_drawing_it_wrote},
	{"a_save_asked_for_is_written_before_the_run_ends", a_save_asked_for_is_written_before_the_run_ends},
	{"opening_reads_the_file_off_the_ui_thread_into_a_new_tab",
     opening_reads_the_file_off_the_ui_thread_into_a_new_tab},
	{"printing_headless_ends_the_label_and_shows_no_dialog", printing_headless_ends_the_label_and_shows_no_dialog},
};

const dd_test_suite fd_reactor_suite = {
	"reactor",
	reactor_cases,
	sizeof reactor_cases / sizeof reactor_cases[0],
};
