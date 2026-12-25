/* fast-draw's window: one window of libdesktop's views. The menu bar's view is the top slot - hidden where the system
   shows the menus in a menu bar of its own - the sidebar's tools and style controls are the left, the document tabs
   are over the drawing, and the drawing fills the rest. The drawing is a canvas painted through draw's recorder by the
   active tab's fd_view, which hears the canvas's pointer, keys and text. The sidebar previews use the same shape
   renderer; the rest are stock controls. Menus, keys, controls and the agent reach the same drawing commands.
   Nothing here names an operating system. */

#include "fd_app.h"

#include "libdesktop/sys/launch.h"
#include "libdesktop/sys/log.h"
#include "libdesktop/sys/path.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum
{
	SLOT_MENU = 1,
	SLOT_SIDEBAR,
	SLOT_TABS,
	SLOT_CANVAS,
	MENU_BAR = 100,
	MENU_FILE,
	MENU_EDIT,
	MENU_VIEW,
	MENU_PAGE,
	MENU_ARRANGE,
	MENU_WINDOW,
	MENU_HELP,
	MENU_CONTEXT,
	/* What a file dialog's answer is for, as its post's token. */
	TOKEN_OPEN = 1,
	TOKEN_SAVE_AS,
	TOKEN_SAVE_CONTINUE, /* a Save changes prompt's Save, for a drawing with no file yet */
	TOKEN_EXPORT,
	TOKEN_WAIT_FOR_PROMPT,
	TOKEN_START_CLOSE_SAVE_AS,
	WINDOW_WIDTH = 1280,
	WINDOW_HEIGHT = 800,
	DIALOG_PAD = 20,          /* dips */
	PALETTE_CELL_HEIGHT = 36, /* dips */
	WHEEL_NOTCH = 48          /* dips a wheel's notch scrolls */
};

/* Above any tab's position, which a tab's event may name it by. */
static const uint64_t first_tab_key = UINT64_C(0x100000000);

static fda_app app;

fda_app* fda_app_get(void)
{
	return &app;
}

/* ---- The tables --------------------------------------------------------------------------------------------------- */

/* The commands, in the order of their ids, which are fd_command's values and the order of their state bytes. Saving,
   exporting and printing write outside the window, and Cut and Copy the clipboard, so an agent needs the write tier;
   Exit ends the session, which an agent ends by closing its input. */
// clang-format off
static const ui_command fda_commands[] = {
	{.id = FD_CMD_FILE_NEW, .text = DD_STR("&New"), .name = DD_STR("file_new"),
	 .keys = {UI_MOD_CTRL | 'N', UI_MOD_META | 'N'}},
	{.id = FD_CMD_FILE_OPEN, .text = DD_STR("&Open..."), .name = DD_STR("file_open"),
	 .keys = {UI_MOD_CTRL | 'O', UI_MOD_META | 'O'}, .flags = UI_COMMAND_NO_REPEAT},
	{.id = FD_CMD_FILE_CLOSE, .text = DD_STR("&Close"), .name = DD_STR("file_close"),
	 .keys = {UI_MOD_CTRL | 'W', UI_MOD_META | 'W'}, .flags = UI_COMMAND_NO_REPEAT},
	{.id = FD_CMD_FILE_SAVE, .text = DD_STR("&Save"), .name = DD_STR("file_save"),
	 .keys = {UI_MOD_CTRL | 'S', UI_MOD_META | 'S'}, .flags = UI_COMMAND_NO_REPEAT, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_FILE_SAVE_AS, .text = DD_STR("Save &As..."), .name = DD_STR("file_save_as"),
	 .flags = UI_COMMAND_NO_REPEAT, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_FILE_EXPORT_PNG, .text = DD_STR("&Export as PNG..."), .name = DD_STR("file_export_as_png"),
	 .flags = UI_COMMAND_NO_REPEAT, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_FILE_PRINT, .text = DD_STR("&Print..."), .name = DD_STR("file_print"),
	 .keys = {UI_MOD_CTRL | 'P', UI_MOD_META | 'P'}, .flags = UI_COMMAND_NO_REPEAT, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_APP_EXIT, .text = DD_STR("E&xit"), .name = DD_STR("file_exit"),
	 .flags = UI_COMMAND_NO_REPEAT, .tier = UI_AGENT_TIER_REFUSED, .role = UI_COMMAND_ROLE_QUIT},
	{.id = FD_CMD_EDIT_UNDO, .text = DD_STR("&Undo"), .name = DD_STR("edit_undo"),
	 .keys = {UI_MOD_CTRL | 'Z', UI_MOD_META | 'Z'}},
	{.id = FD_CMD_EDIT_REDO, .text = DD_STR("&Redo"), .name = DD_STR("edit_redo"),
	 .keys = {UI_MOD_CTRL | 'Y', UI_MOD_CTRL | UI_MOD_SHIFT | 'Z', UI_MOD_META | UI_MOD_SHIFT | 'Z'}},
	{.id = FD_CMD_EDIT_CUT, .text = DD_STR("Cu&t"), .name = DD_STR("edit_cut"),
	 .keys = {UI_MOD_CTRL | 'X', UI_MOD_META | 'X'}, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_EDIT_COPY, .text = DD_STR("&Copy"), .name = DD_STR("edit_copy"),
	 .keys = {UI_MOD_CTRL | 'C', UI_MOD_META | 'C'}, .tier = UI_AGENT_TIER_WRITE},
	{.id = FD_CMD_EDIT_PASTE, .text = DD_STR("&Paste"), .name = DD_STR("edit_paste"),
	 .keys = {UI_MOD_CTRL | 'V', UI_MOD_META | 'V'}},
	{.id = FD_CMD_EDIT_CLEAR, .text = DD_STR("&Delete"), .name = DD_STR("edit_delete"),
	 .keys = {UI_KEY_DELETE}},
	{.id = FD_CMD_EDIT_DUPLICATE, .text = DD_STR("Dupl&icate"), .name = DD_STR("edit_duplicate"),
	 .keys = {UI_MOD_CTRL | 'D', UI_MOD_META | 'D'}},
	{.id = FD_CMD_EDIT_SELECT_ALL, .text = DD_STR("Select &All"), .name = DD_STR("edit_select_all"),
	 .keys = {UI_MOD_CTRL | 'A', UI_MOD_META | 'A'}},
	{.id = FD_CMD_EDIT_TEXT, .text = DD_STR("Edit &Label"), .name = DD_STR("edit_edit_label"),
	 .keys = {UI_KEY_F1 + 1}, .flags = UI_COMMAND_NO_REPEAT},
	{.id = FD_CMD_VIEW_ZOOM_IN, .text = DD_STR("Zoom &In"), .name = DD_STR("view_zoom_in"),
	 .keys = {UI_MOD_CTRL | UI_KEY_EQUALS, UI_MOD_CTRL | UI_KEY_ADD, UI_MOD_META | UI_KEY_EQUALS}},
	{.id = FD_CMD_VIEW_ZOOM_OUT, .text = DD_STR("Zoom &Out"), .name = DD_STR("view_zoom_out"),
	 .keys = {UI_MOD_CTRL | UI_KEY_MINUS, UI_MOD_CTRL | UI_KEY_SUBTRACT, UI_MOD_META | UI_KEY_MINUS}},
	{.id = FD_CMD_VIEW_ZOOM_ACTUAL, .text = DD_STR("&Actual Size"), .name = DD_STR("view_actual_size"),
	 .keys = {UI_MOD_CTRL | '0', UI_MOD_META | '0'}},
	{.id = FD_CMD_VIEW_ZOOM_FIT, .text = DD_STR("&Fit Page"), .name = DD_STR("view_fit_page"),
	 .keys = {UI_MOD_CTRL | '9', UI_MOD_META | '9'}},
	{.id = FD_CMD_VIEW_GRID, .text = DD_STR("&Grid"), .name = DD_STR("view_grid"),
	 .flags = UI_COMMAND_CHECKABLE},
	{.id = FD_CMD_VIEW_SNAP, .text = DD_STR("S&nap to Grid"), .name = DD_STR("view_snap_to_grid"),
	 .flags = UI_COMMAND_CHECKABLE},
	{.id = FD_CMD_VIEW_PAPER_COLOUR, .text = DD_STR("&Paper Colour..."), .name = DD_STR("view_paper_colour"),
	 .flags = UI_COMMAND_NO_REPEAT},
	{.id = FD_CMD_PAGE_LETTER_LANDSCAPE, .text = DD_STR("&Letter Landscape"),
	 .name = DD_STR("view_page_size_letter_landscape"), .flags = UI_COMMAND_RADIO, .group = 1},
	{.id = FD_CMD_PAGE_LETTER_PORTRAIT, .text = DD_STR("Letter &Portrait"),
	 .name = DD_STR("view_page_size_letter_portrait"), .flags = UI_COMMAND_RADIO, .group = 1},
	{.id = FD_CMD_PAGE_A4_LANDSCAPE, .text = DD_STR("&A4 Landscape"),
	 .name = DD_STR("view_page_size_a4_landscape"), .flags = UI_COMMAND_RADIO, .group = 1},
	{.id = FD_CMD_PAGE_A4_PORTRAIT, .text = DD_STR("A&4 Portrait"),
	 .name = DD_STR("view_page_size_a4_portrait"), .flags = UI_COMMAND_RADIO, .group = 1},
	{.id = FD_CMD_PAGE_A3_LANDSCAPE, .text = DD_STR("A&3 Landscape"),
	 .name = DD_STR("view_page_size_a3_landscape"), .flags = UI_COMMAND_RADIO, .group = 1},
	{.id = FD_CMD_VIEW_SIDEBAR, .text = DD_STR("&Sidebar"), .name = DD_STR("view_sidebar"),
	 .flags = UI_COMMAND_CHECKABLE},
	{.id = FD_CMD_OBJECT_FRONT, .text = DD_STR("Bring to &Front"), .name = DD_STR("arrange_bring_to_front")},
	{.id = FD_CMD_OBJECT_BACK, .text = DD_STR("Send to &Back"), .name = DD_STR("arrange_send_to_back")},
	{.id = FD_CMD_OBJECT_FORWARD, .text = DD_STR("Bring F&orward"), .name = DD_STR("arrange_bring_forward")},
	{.id = FD_CMD_OBJECT_BACKWARD, .text = DD_STR("Send Back&ward"), .name = DD_STR("arrange_send_backward")},
	{.id = FD_CMD_ALIGN_LEFT, .text = DD_STR("Align &Left"), .name = DD_STR("arrange_align_left")},
	{.id = FD_CMD_ALIGN_CENTRE, .text = DD_STR("Align &Centre"), .name = DD_STR("arrange_align_centre")},
	{.id = FD_CMD_ALIGN_RIGHT, .text = DD_STR("Align &Right"), .name = DD_STR("arrange_align_right")},
	{.id = FD_CMD_ALIGN_TOP, .text = DD_STR("Align &Top"), .name = DD_STR("arrange_align_top")},
	{.id = FD_CMD_ALIGN_MIDDLE, .text = DD_STR("Align &Middle"), .name = DD_STR("arrange_align_middle")},
	{.id = FD_CMD_ALIGN_BOTTOM, .text = DD_STR("Align Botto&m"), .name = DD_STR("arrange_align_bottom")},
	{.id = FD_CMD_WINDOW_NEXT_TAB, .text = DD_STR("&Next Tab"), .name = DD_STR("window_next_tab"),
	 .keys = {UI_MOD_CTRL | UI_KEY_TAB}},
	{.id = FD_CMD_WINDOW_PREV_TAB, .text = DD_STR("&Previous Tab"), .name = DD_STR("window_previous_tab"),
	 .keys = {UI_MOD_CTRL | UI_MOD_SHIFT | UI_KEY_TAB}},
	{.id = FD_CMD_APP_ABOUT, .text = DD_STR("&About fast-draw..."), .name = DD_STR("help_about_fast_draw"),
	 .flags = UI_COMMAND_NO_REPEAT, .role = UI_COMMAND_ROLE_ABOUT},
};
// clang-format on

_Static_assert(sizeof fda_commands / sizeof fda_commands[0] == FDA_COMMAND_COUNT, "a state byte for each command");
_Static_assert(FDA_COMMAND_COUNT == (int)FD_CMD_APP_ABOUT, "the commands are fd_command's, in order");

// clang-format off
static const ui_menu_entry fda_file_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_NEW},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_OPEN},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_CLOSE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_SAVE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_SAVE_AS},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_EXPORT_PNG},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_FILE_PRINT},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_APP_EXIT},
};

static const ui_menu_entry fda_edit_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_UNDO},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_REDO},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_CUT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_COPY},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_PASTE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_CLEAR},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_DUPLICATE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_SELECT_ALL},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_TEXT},
};

static const ui_menu_entry fda_page_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_PAGE_LETTER_LANDSCAPE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_PAGE_LETTER_PORTRAIT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_PAGE_A4_LANDSCAPE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_PAGE_A4_PORTRAIT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_PAGE_A3_LANDSCAPE},
};

static const ui_menu_entry fda_view_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_ZOOM_IN},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_ZOOM_OUT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_ZOOM_ACTUAL},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_ZOOM_FIT},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_GRID},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_SNAP},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_PAPER_COLOUR},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_PAGE},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_VIEW_SIDEBAR},
};

static const ui_menu_entry fda_arrange_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_FRONT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_BACK},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_FORWARD},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_BACKWARD},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_LEFT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_CENTRE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_RIGHT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_TOP},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_MIDDLE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_ALIGN_BOTTOM},
};

/* File > Close closes the tab, so the Window menu only moves between them. */
static const ui_menu_entry fda_window_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_WINDOW_NEXT_TAB},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_WINDOW_PREV_TAB},
};

static const ui_menu_entry fda_help_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_APP_ABOUT},
};

/* What the secondary button, the menu key or Shift+F10 opens over the drawing. */
static const ui_menu_entry fda_context_entries[] = {
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_CUT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_COPY},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_PASTE},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_DUPLICATE},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_CLEAR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_EDIT_TEXT},
	{.kind = UI_MENU_SEPARATOR},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_FRONT},
	{.kind = UI_MENU_COMMAND, .command = FD_CMD_OBJECT_BACK},
};

static const ui_menu_entry fda_bar_entries[] = {
	{.kind = UI_MENU_SUBMENU, .menu = MENU_FILE},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_EDIT},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_VIEW},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_ARRANGE},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_WINDOW},
	{.kind = UI_MENU_SUBMENU, .menu = MENU_HELP},
};

static const ui_menu fda_menus[] = {
	{.id = MENU_BAR, .text = DD_STR("Menu bar"), .entries = fda_bar_entries,
	 .entry_count = (uint32_t)(sizeof fda_bar_entries / sizeof fda_bar_entries[0])},
	{.id = MENU_FILE, .text = DD_STR("&File"), .entries = fda_file_entries,
	 .entry_count = (uint32_t)(sizeof fda_file_entries / sizeof fda_file_entries[0])},
	{.id = MENU_EDIT, .text = DD_STR("&Edit"), .entries = fda_edit_entries,
	 .entry_count = (uint32_t)(sizeof fda_edit_entries / sizeof fda_edit_entries[0])},
	{.id = MENU_VIEW, .text = DD_STR("&View"), .entries = fda_view_entries,
	 .entry_count = (uint32_t)(sizeof fda_view_entries / sizeof fda_view_entries[0])},
	{.id = MENU_PAGE, .text = DD_STR("Page Si&ze"), .entries = fda_page_entries,
	 .entry_count = (uint32_t)(sizeof fda_page_entries / sizeof fda_page_entries[0])},
	{.id = MENU_ARRANGE, .text = DD_STR("&Arrange"), .entries = fda_arrange_entries,
	 .entry_count = (uint32_t)(sizeof fda_arrange_entries / sizeof fda_arrange_entries[0])},
	{.id = MENU_WINDOW, .text = DD_STR("&Window"), .entries = fda_window_entries,
	 .entry_count = (uint32_t)(sizeof fda_window_entries / sizeof fda_window_entries[0])},
	{.id = MENU_HELP, .text = DD_STR("&Help"), .entries = fda_help_entries,
	 .entry_count = (uint32_t)(sizeof fda_help_entries / sizeof fda_help_entries[0])},
	{.id = MENU_CONTEXT, .text = DD_STR("Drawing"), .entries = fda_context_entries,
	 .entry_count = (uint32_t)(sizeof fda_context_entries / sizeof fda_context_entries[0])},
};
// clang-format on

static const ui_app_def fda_tables = {
	.name = DD_STR("fast-draw"),
	.command_count = FDA_COMMAND_COUNT,
	.commands = fda_commands,
	.command_states = app.command_states,
	.menus = fda_menus,
	.menu_count = (uint32_t)(sizeof fda_menus / sizeof fda_menus[0]),
	.menu_bar = MENU_BAR,
};

/* ---- The views ---------------------------------------------------------------------------------------------------- */

static const ui_slot fda_slots[] = {
	{.slot = SLOT_MENU, .dock = UI_TOP},
	{.slot = SLOT_SIDEBAR, .dock = UI_LEFT},
	{.slot = SLOT_TABS, .dock = UI_TOP},
	{.slot = SLOT_CANVAS, .dock = UI_FILL},
};

static const ui_def fda_menu_def[] = {
	{.kind = UI_ROW, .children = 1},
	{.kind = UI_MENU_BAR, .id = FDA_ID_MENU_BAR, .grow = 1, .state = offsetof(fda_menu_view, bar), .group = MENU_BAR},
};

/* The drawings' tabs, each closable, dragged into another order, and + for a new one. */
static const ui_def fda_tabs_def[] = {
	{.kind = UI_ROW, .children = 2, .height = FDA_TAB_HEIGHT, .align = UI_ALIGN_CENTRE},
	{.kind = UI_TABS,
     .id = FDA_ID_TABS,
     .grow = 1,
     .style = UI_TABS_DOCUMENT,
     .state = offsetof(fda_tabs_view, tabs),
     .extra = offsetof(fda_tabs_view, items),
     .extra_capacity = sizeof(((fda_tabs_view*)0)->items),
     .text = DD_STR("Drawings")},
	{.kind = UI_BUTTON,
     .id = FDA_ID_NEW_TAB,
     .style = UI_BUTTON_FLAT,
     .state = offsetof(fda_tabs_view, add),
     .text = DD_STR("+")},
};

/* Tab walks the window's controls; the drawing handles keys not taken by navigation or accelerators. */
static const ui_def fda_canvas_def[] = {
	{.kind = UI_COLUMN, .children = 1},
	{.kind = UI_CANVAS,
     .id = FDA_ID_CANVAS,
     .grow = 1,
     .align = UI_ALIGN_STRETCH,
     .state = offsetof(fda_canvas_view, canvas),
     .text = DD_STR("Drawing"),
     .flags = UI_FOCUSABLE},
};

/* The tools - Select, Text and each shape - and the style new shapes take, which a selection's style shows and is
   changed through. */
// clang-format off
#define SHAPE_TILE(shape, label) \
	{.kind = UI_CANVAS, .id = FDA_ID_SHAPE_FIRST + (shape), .height = PALETTE_CELL_HEIGHT, .align = UI_ALIGN_STRETCH, \
	 .state = offsetof(fda_sidebar_view, shapes) + (shape) * sizeof(ui_canvas_state), .text = DD_STR(label), \
	 .flags = UI_FOCUSABLE | UI_TOOLTIP}

static const ui_def fda_sidebar_def[] = {
	{.kind = UI_SCROLL, .id = FDA_ID_SIDEBAR_SCROLL, .children = 1, .width = FDA_SIDEBAR_WIDTH,
	 .style = UI_SCROLL_VERTICAL, .state = offsetof(fda_sidebar_view, scroll)},
	{.kind = UI_COLUMN, .children = 18, .pad = 8, .gap = 4},
	{.kind = UI_LABEL, .id = FDA_ID_SHAPES_HEADING, .style = UI_TEXT_HEADING,
	 .state = offsetof(fda_sidebar_view, shapes_heading), .text = DD_STR("Shapes")},
	{.kind = UI_GRID, .children = 2, .columns = 2, .gap = 2},
	{.kind = UI_BUTTON, .id = FDA_ID_TOOL_FIRST, .height = 22, .style = UI_BUTTON_TOGGLE,
	 .state = offsetof(fda_sidebar_view, tools), .text = DD_STR("Select")},
	{.kind = UI_BUTTON, .id = FDA_ID_TOOL_FIRST + 1, .height = 22, .style = UI_BUTTON_TOGGLE,
	 .state = offsetof(fda_sidebar_view, tools) + sizeof(ui_button_state), .text = DD_STR("Text")},
	{.kind = UI_GRID, .children = FD_SHAPE_COUNT, .columns = 4, .gap = 2},
	SHAPE_TILE(FD_SHAPE_RECTANGLE, "Rectangle"),
	SHAPE_TILE(FD_SHAPE_ROUND_RECT, "Rounded"),
	SHAPE_TILE(FD_SHAPE_ELLIPSE, "Ellipse"),
	SHAPE_TILE(FD_SHAPE_DIAMOND, "Decision"),
	SHAPE_TILE(FD_SHAPE_TRIANGLE, "Triangle"),
	SHAPE_TILE(FD_SHAPE_HEXAGON, "Service"),
	SHAPE_TILE(FD_SHAPE_PARALLELOGRAM, "Data"),
	SHAPE_TILE(FD_SHAPE_CHEVRON, "Stage"),
	SHAPE_TILE(FD_SHAPE_CYLINDER, "Database"),
	SHAPE_TILE(FD_SHAPE_COMPONENT, "Component"),
	SHAPE_TILE(FD_SHAPE_DOCUMENT, "Document"),
	SHAPE_TILE(FD_SHAPE_NOTE, "Note"),
	SHAPE_TILE(FD_SHAPE_CLOUD, "Cloud"),
	SHAPE_TILE(FD_SHAPE_ACTOR, "Actor"),
	SHAPE_TILE(FD_SHAPE_LINE, "Line"),
	SHAPE_TILE(FD_SHAPE_ARROW, "Arrow"),
	{.kind = UI_SEPARATOR, .id = FDA_ID_RULE_1, .state = offsetof(fda_sidebar_view, rule_1)},
	{.kind = UI_LABEL, .id = FDA_ID_FILL_HEADING, .style = UI_TEXT_HEADING,
	 .state = offsetof(fda_sidebar_view, fill_heading), .text = DD_STR("Fill")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_CHECK, .id = FDA_ID_FILLED, .grow = 1, .state = offsetof(fda_sidebar_view, filled),
	 .text = DD_STR("Filled")},
	{.kind = UI_COLOR, .id = FDA_ID_FILL_COLOUR, .height = 22, .state = offsetof(fda_sidebar_view, fill),
	 .text = DD_STR("Fill colour")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_CHECK, .id = FDA_ID_GRADIENT, .grow = 1, .state = offsetof(fda_sidebar_view, gradient),
	 .text = DD_STR("Gradient")},
	{.kind = UI_COLOR, .id = FDA_ID_FILL_END, .height = 22, .state = offsetof(fda_sidebar_view, fill_end),
	 .text = DD_STR("Gradient's end colour")},
	{.kind = UI_DROPDOWN, .id = FDA_ID_DIRECTION, .children = 2, .height = 22,
	 .state = offsetof(fda_sidebar_view, direction), .text = DD_STR("Gradient direction")},
	{.kind = UI_LABEL, .id = FDA_ID_DIRECTION_DOWN, .text = DD_STR("Downwards")},
	{.kind = UI_LABEL, .id = FDA_ID_DIRECTION_RIGHT, .text = DD_STR("To the right")},
	{.kind = UI_SEPARATOR, .id = FDA_ID_RULE_2, .state = offsetof(fda_sidebar_view, rule_2)},
	{.kind = UI_LABEL, .id = FDA_ID_LINE_HEADING, .style = UI_TEXT_HEADING,
	 .state = offsetof(fda_sidebar_view, line_heading), .text = DD_STR("Line")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_CHECK, .id = FDA_ID_STROKED, .grow = 1, .state = offsetof(fda_sidebar_view, stroked),
	 .text = DD_STR("Stroked")},
	{.kind = UI_COLOR, .id = FDA_ID_LINE_COLOUR, .height = 22, .state = offsetof(fda_sidebar_view, line),
	 .text = DD_STR("Line colour")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_LABEL, .id = FDA_ID_WIDTH_LABEL, .grow = 1, .state = offsetof(fda_sidebar_view, width_label),
	 .text = DD_STR("Width")},
	{.kind = UI_NUMBER, .id = FDA_ID_WIDTH, .height = 22, .state = offsetof(fda_sidebar_view, width),
	 .text = DD_STR("Line width"), .min = 1, .max = FD_LINE_WIDTH_MAX, .step = 1},
	{.kind = UI_ROW, .children = 2, .gap = 4},
	{.kind = UI_BUTTON, .id = FDA_ID_START_ARROW, .height = 22, .grow = 1, .style = UI_BUTTON_TOGGLE,
	 .state = offsetof(fda_sidebar_view, start_arrow), .text = DD_STR("Arrow at the start")},
	{.kind = UI_BUTTON, .id = FDA_ID_END_ARROW, .height = 22, .grow = 1, .style = UI_BUTTON_TOGGLE,
	 .state = offsetof(fda_sidebar_view, end_arrow), .text = DD_STR("Arrow at the end")},
	{.kind = UI_SEPARATOR, .id = FDA_ID_RULE_3, .state = offsetof(fda_sidebar_view, rule_3)},
	{.kind = UI_LABEL, .id = FDA_ID_TEXT_HEADING, .style = UI_TEXT_HEADING,
	 .state = offsetof(fda_sidebar_view, text_heading), .text = DD_STR("Text")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_LABEL, .id = FDA_ID_TEXT_COLOUR_LABEL, .grow = 1,
	 .state = offsetof(fda_sidebar_view, text_colour_label), .text = DD_STR("Colour")},
	{.kind = UI_COLOR, .id = FDA_ID_TEXT_COLOUR, .height = 22, .state = offsetof(fda_sidebar_view, text_colour),
	 .text = DD_STR("Text colour")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_CENTRE},
	{.kind = UI_LABEL, .id = FDA_ID_SIZE_LABEL, .grow = 1, .state = offsetof(fda_sidebar_view, size_label),
	 .text = DD_STR("Size")},
	{.kind = UI_NUMBER, .id = FDA_ID_FONT_SIZE, .height = 22, .state = offsetof(fda_sidebar_view, font_size),
	 .text = DD_STR("Text size"), .min = 6, .max = 72, .step = 1},
	{.kind = UI_LABEL, .id = FDA_ID_HINT, .style = UI_TEXT_SMALL, .state = offsetof(fda_sidebar_view, hint),
	 .text = DD_STR("Defaults for new shapes")},
};
#undef SHAPE_TILE
// clang-format on

static const ui_def fda_message_def[] = {
	{.kind = UI_COLUMN, .children = 2, .pad = DIALOG_PAD, .gap = 16},
	{.kind = UI_LABEL,
     .id = FDA_ID_MESSAGE_TEXT,
     .state = offsetof(fda_message_view, text),
     .buffer = offsetof(fda_message_view, text_buf),
     .capacity = sizeof(((fda_message_view*)0)->text_buf),
     .flags = UI_WRAP | UI_SELECTABLE},
	{.kind = UI_BUTTON,
     .id = FDA_ID_MESSAGE_OK,
     .align = UI_ALIGN_END,
     .state = offsetof(fda_message_view, ok),
     .text = DD_STR("OK"),
     .flags = UI_PRIMARY | UI_CANCEL},
};

/* Save changes to a drawing about to close? */
static const ui_def fda_prompt_def[] = {
	{.kind = UI_COLUMN, .children = 2, .pad = DIALOG_PAD, .gap = 16},
	{.kind = UI_LABEL,
     .id = FDA_ID_PROMPT_TEXT,
     .state = offsetof(fda_prompt_view, text),
     .buffer = offsetof(fda_prompt_view, text_buf),
     .capacity = sizeof(((fda_prompt_view*)0)->text_buf),
     .flags = UI_WRAP},
	{.kind = UI_ROW, .children = 3, .gap = 8, .align = UI_ALIGN_END},
	{.kind = UI_BUTTON,
     .id = FDA_ID_PROMPT_SAVE,
     .state = offsetof(fda_prompt_view, save),
     .text = DD_STR("Save"),
     .flags = UI_PRIMARY},
	{.kind = UI_BUTTON,
     .id = FDA_ID_PROMPT_DISCARD,
     .state = offsetof(fda_prompt_view, discard),
     .text = DD_STR("Don't Save")},
	{.kind = UI_BUTTON,
     .id = FDA_ID_PROMPT_CANCEL,
     .state = offsetof(fda_prompt_view, cancel),
     .text = DD_STR("Cancel"),
     .flags = UI_CANCEL},
};

/* The paper's colour, applied on OK as one change. */
static const ui_def fda_paper_def[] = {
	{.kind = UI_COLUMN, .children = 2, .pad = DIALOG_PAD, .gap = 16},
	{.kind = UI_COLOR,
     .id = FDA_ID_PAPER_COLOUR,
     .state = offsetof(fda_paper_view, colour),
     .text = DD_STR("Paper colour")},
	{.kind = UI_ROW, .children = 2, .gap = 8, .align = UI_ALIGN_END},
	{.kind = UI_BUTTON,
     .id = FDA_ID_PAPER_OK,
     .state = offsetof(fda_paper_view, ok),
     .text = DD_STR("OK"),
     .flags = UI_PRIMARY},
	{.kind = UI_BUTTON,
     .id = FDA_ID_PAPER_CANCEL,
     .state = offsetof(fda_paper_view, cancel),
     .text = DD_STR("Cancel"),
     .flags = UI_CANCEL},
};

static const char fda_about[] = "fast-draw " FD_VERSION "\n\nA small vector drawing program.";

/* ---- Small things ------------------------------------------------------------------------------------------------- */

static dd_string none(void)
{
	return dd_string_make(NULL, 0);
}

static int width_of(size_t length)
{
	return length < (size_t)INT_MAX ? (int)length : INT_MAX;
}

static const char* chars_of(dd_string text)
{
	return text.p != NULL ? (const char*)text.p : "";
}

static uint8_t lower(uint8_t c)
{
	return c >= 'A' && c <= 'Z' ? (uint8_t)(c - 'A' + 'a') : c;
}

static bool same_letters(dd_string text, const char* word)
{
	const size_t length = strlen(word);
	if (text.len != length)
	{
		return false;
	}
	for (size_t i = 0; i < length; ++i)
	{
		if (lower(text.p[i]) != lower((uint8_t)word[i]))
		{
			return false;
		}
	}
	return true;
}

static void log_line(const char* text)
{
	sys_log* log = pf_log();
	if (log != NULL)
	{
		sys_log_write(log, SYS_LOG_MESSAGE, dd_string_cstr("fast-draw"), dd_string_cstr(text));
	}
}

static ld_string_buf buffer_of(char* storage, size_t size)
{
	dd_slice_u8 slice;
	slice.p = (uint8_t*)storage;
	slice.len = size;
	return ld_string_buf_make(slice);
}

/* A drawing's title: its file's name, or Untitled N. */
static void title_of(const fd_view* v, char* out, size_t size)
{
	ld_string_buf b = buffer_of(out, size);
	fd_document_title(v->doc, &b);
}

static void set_view_header(ui_view* view, const ui_def* def, uint32_t count, uint32_t size, const char* name)
{
	view->def = def;
	view->count = count;
	view->size = size;
	view->name = dd_string_cstr(name);
}

/* ---- Pure rules --------------------------------------------------------------------------------------------------- */

int32_t fda_close_index(int32_t index, int32_t active, int32_t count)
{
	const int32_t left = count - 1;
	if (left <= 0)
	{
		return -1;
	}
	if (index != active && active >= 0)
	{
		return active > index ? active - 1 : active;
	}
	return index < left - 1 ? index : left - 1;
}

int32_t fda_step_index(int32_t active, int32_t delta, int32_t count)
{
	if (count < 2)
	{
		return active;
	}
	return ((active + delta) % count + count) % count;
}

ui_color fda_ui_colour(fd_colour colour)
{
	const uint32_t r = colour >> 16 & 0xFFu;
	const uint32_t g = colour >> 8 & 0xFFu;
	const uint32_t b = colour & 0xFFu;
	return (ui_color)(0xFF000000u | b << 16 | g << 8 | r);
}

fd_colour fda_fd_colour(ui_color colour)
{
	const uint32_t r = colour & 0xFFu;
	const uint32_t g = colour >> 8 & 0xFFu;
	const uint32_t b = colour >> 16 & 0xFFu;
	return fd_rgb(r, g, b);
}

static int32_t clamp_rounded(double value, int32_t low, int32_t high)
{
	if (!(value > (double)low))
	{
		return low;
	}
	if (value > (double)high)
	{
		return high;
	}
	return (int32_t)lround(value);
}

bool fda_style_change(fd_style* style, uint32_t id, int64_t value, double number)
{
	switch (id)
	{
	case FDA_ID_FILLED: style->has_fill = value != 0; return true;
	case FDA_ID_FILL_COLOUR:
		style->fill = fda_fd_colour((ui_color)value);
		style->has_fill = true;
		return true;
	case FDA_ID_GRADIENT: style->gradient = value != 0; return true;
	case FDA_ID_FILL_END:
		style->fill_end = fda_fd_colour((ui_color)value);
		style->gradient = true;
		return true;
	case FDA_ID_DIRECTION:
		style->direction = value == (int64_t)FDA_ID_DIRECTION_RIGHT ? FD_GRADIENT_RIGHT : FD_GRADIENT_DOWN;
		style->gradient = true;
		return true;
	case FDA_ID_STROKED: style->has_line = value != 0; return true;
	case FDA_ID_LINE_COLOUR:
		style->line = fda_fd_colour((ui_color)value);
		style->has_line = true;
		return true;
	case FDA_ID_WIDTH: style->line_width = clamp_rounded(number, 1, FD_LINE_WIDTH_MAX); return true;
	case FDA_ID_START_ARROW: style->start_arrow = value != 0; return true;
	case FDA_ID_END_ARROW: style->end_arrow = value != 0; return true;
	case FDA_ID_TEXT_COLOUR: style->text_colour = fda_fd_colour((ui_color)value); return true;
	case FDA_ID_FONT_SIZE: style->font_size = clamp_rounded(number, 6, 72); return true;
	default: return false;
	}
}

/* ---- Messages ----------------------------------------------------------------------------------------------------- */

static uint32_t message_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	(void)ctx;
	(void)reply;
	if (e->type == (uint16_t)UI_EV_PRESS && e->id == FDA_ID_MESSAGE_OK)
	{
		ui_view_close(view);
		return UI_DONE;
	}
	return UI_DEFAULT;
}

/* The message dialog over the window, or its words changed where it shows already. */
static void show_message(fda_app* a, const char* title, const char* text)
{
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (w == NULL)
	{
		return;
	}
	if (ui_view_shown(&a->message.view))
	{
		(void)ui_set_text(&a->message.view, FDA_ID_MESSAGE_TEXT, dd_string_cstr(text));
		return;
	}
	memset(&a->message, 0, sizeof a->message);
	set_view_header(&a->message.view, fda_message_def, (uint32_t)(sizeof fda_message_def / sizeof fda_message_def[0]),
	                (uint32_t)sizeof a->message, "message");
	(void)snprintf(a->message.text_buf, sizeof a->message.text_buf, "%s", text);
	ui_dialog_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.title = dd_string_cstr(title);
	desc.flags = UI_DIALOG_MODAL;
	if (ui_dialog_show(w, &a->message.view, message_heard, a, &desc) != DD_OK)
	{
		log_line("the message dialog could not be shown");
	}
}

void fda_report(fda_app* a, const char* message)
{
	if (message == NULL || message[0] == 0)
	{
		return;
	}
	log_line(message);
	if (a->headless || a->agent)
	{
		return;
	}
	show_message(a, "fast-draw", message);
}

bool fda_dialog_shown(const fda_app* a)
{
	return a->file_dialog_open || ui_view_shown(&a->message.view) || ui_view_shown(&a->prompt.view) ||
	       ui_view_shown(&a->paper.view);
}

void fda_error_message(dd_string action, dd_string path, const dd_error* error, char* out, size_t size)
{
	const dd_string file = sys_path_file_name(path);
	if (error != NULL && error->text[0] != 0)
	{
		(void)snprintf(out, size, "Could not %.*s %.*s.\n\n%s", width_of(action.len), chars_of(action),
		               width_of(file.len), chars_of(file), error->text);
	}
	else
	{
		(void)snprintf(out, size, "Could not %.*s %.*s.", width_of(action.len), chars_of(action), width_of(file.len),
		               chars_of(file));
	}
}

/* ---- The tabs ----------------------------------------------------------------------------------------------------- */

fd_view* fda_active_view(fda_app* a)
{
	if (a->active < 0 || (uint32_t)a->active >= a->count)
	{
		return NULL;
	}
	return a->views[a->active];
}

static int32_t index_of_key(const fda_app* a, uint64_t key)
{
	for (uint32_t i = 0; i < a->count; ++i)
	{
		if (a->keys[i] == key)
		{
			return (int32_t)i;
		}
	}
	return -1;
}

/* A tab's event names it by its key, or by its position where the control has no key for it. */
static int32_t index_of_item(const fda_app* a, uint64_t item)
{
	const int32_t found = index_of_key(a, item);
	if (found >= 0)
	{
		return found;
	}
	return item < (uint64_t)a->count ? (int32_t)item : -1;
}

/* The canvas takes the keyboard back when nothing has it, and never from what took it: a menu, a control or a
   dialog. */
static void keep_focus(fda_app* a)
{
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (w == NULL || !ui_view_shown(&a->canvas.view))
	{
		return;
	}
	const ui_view* focused = ui_window_focus(w);
	if (focused == NULL || (focused == &a->canvas.view && a->canvas.view.focus != FDA_ID_CANVAS))
	{
		(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
	}
}

static void activate(fda_app* a, int32_t index)
{
	if (index < 0 || (uint32_t)index >= a->count)
	{
		return;
	}
	fd_view* previous = fda_active_view(a);
	if (previous != NULL && index != a->active)
	{
		fd_view_cancel_drag(previous);
		fd_view_end_editing(previous);
	}
	a->active = index;
	(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
	fda_refresh(a);
}

static fd_view* add_view(fda_app* a, fd_view* v)
{
	if (v == NULL)
	{
		return NULL;
	}
	if (a->count >= (uint32_t)FDA_TABS)
	{
		fd_view_destroy(v);
		fda_report(a, "No more drawings can be open at once: close one first.");
		return NULL;
	}
	if (a->active >= 0 && a->canvas.view.scale > 0.0f)
	{
		fd_view_set_viewport(v, a->views[a->active]->viewport, (double)a->canvas.view.scale);
	}
	a->views[a->count] = v;
	a->keys[a->count] = a->next_key++;
	a->count += 1;
	activate(a, (int32_t)a->count - 1);
	return v;
}

fd_view* fda_new_document(fda_app* a)
{
	fd_document* d = fd_document_create(a->alloc);
	if (d != NULL)
	{
		d->untitled = a->next_untitled++;
	}
	fd_view* v = add_view(a, d != NULL ? fd_view_create(a->alloc, d) : NULL);
	if (v == NULL && a->count < (uint32_t)FDA_TABS)
	{
		fda_report(a, "Could not create a new drawing.");
	}
	return v;
}

/* A file named for a job: DD_OK, or why not. */
static dd_status check_job_path(dd_string path, dd_error* error)
{
	if (path.len == 0)
	{
		return dd_fail(error, DD_INVALID_ARGUMENT, dd_string_cstr("no file is named"));
	}
	if (path.len > (size_t)FD_PATH_TEXT)
	{
		return dd_fail(error, DD_TOO_LARGE, dd_string_cstr("the path is too long"));
	}
	return DD_OK;
}

dd_status fda_open_path(fda_app* a, dd_string path, ui_agent* agent, ui_agent_job_id job, dd_error* error)
{
	/* The reads under way each take a tab when done. */
	if (a->count + fda_jobs_opening(&a->jobs) >= (uint32_t)FDA_TABS)
	{
		return dd_fail(error, DD_LIMIT, dd_string_cstr("no more drawings can be open at once: close one first"));
	}
	const dd_status checked = check_job_path(path, error);
	if (checked != DD_OK)
	{
		return checked;
	}
	fda_job request;
	memset(&request, 0, sizeof request);
	request.kind = FDA_JOB_OPEN;
	request.agent = agent;
	request.agent_job = job;
	request.doc = fd_document_create(a->alloc);
	if (request.doc == NULL)
	{
		return dd_fail(error, DD_NO_MEMORY, dd_string_cstr("there is not enough memory"));
	}
	request.path_len = (uint32_t)path.len;
	memcpy(request.path, path.p, path.len);
	return fda_jobs_submit(&a->jobs, &request, error);
}

static void remove_tab(fda_app* a, int32_t index)
{
	if (index < 0 || (uint32_t)index >= a->count)
	{
		return;
	}
	const int32_t next = fda_close_index(index, a->active, (int32_t)a->count);
	fd_view_destroy(a->views[index]);
	for (uint32_t i = (uint32_t)index; i + 1 < a->count; ++i)
	{
		a->views[i] = a->views[i + 1];
		a->keys[i] = a->keys[i + 1];
	}
	a->count -= 1;
	a->views[a->count] = NULL;
	a->keys[a->count] = 0;
	a->active = -1;
	if (next < 0)
	{
		(void)fda_new_document(a);
		return;
	}
	activate(a, next);
}

/* A tab dragged from one position to another, its drawing with it. */
static void move_tab(fda_app* a, int32_t from, int64_t to)
{
	if (from < 0 || (uint32_t)from >= a->count || to < 0 || to >= (int64_t)a->count || to == from)
	{
		return;
	}
	const uint64_t active_key = a->active >= 0 ? a->keys[a->active] : 0;
	fd_view* v = a->views[from];
	const uint64_t key = a->keys[from];
	const int32_t target = (int32_t)to;
	if (target > from)
	{
		for (int32_t i = from; i < target; ++i)
		{
			a->views[i] = a->views[i + 1];
			a->keys[i] = a->keys[i + 1];
		}
	}
	else
	{
		for (int32_t i = from; i > target; --i)
		{
			a->views[i] = a->views[i - 1];
			a->keys[i] = a->keys[i - 1];
		}
	}
	a->views[target] = v;
	a->keys[target] = key;
	a->active = index_of_key(a, active_key);
	fda_refresh(a);
}

/* ---- The chrome --------------------------------------------------------------------------------------------------- */

static void sync_tabs(fda_app* a)
{
	for (uint32_t i = 0; i < a->count; ++i)
	{
		ui_tab_item* item = &a->tabs.items[i];
		char title[sizeof item->text];
		const bool modified = fd_document_modified(a->views[i]->doc);
		title_of(a->views[i], title, sizeof title);
		item->key = a->keys[i];
		item->flags = (uint32_t)UI_TAB_CLOSABLE | (modified ? (uint32_t)UI_TAB_MODIFIED : 0u);
		(void)snprintf(item->text, sizeof item->text, "%s%s", title, modified ? " \xE2\x80\xA2" : "");
	}
	a->tabs.tabs.count = a->count;
	a->tabs.tabs.selected = a->active >= 0 ? (uint32_t)a->active : 0u;
	ui_update(&a->tabs.view, FDA_ID_TABS);
}

static void sync_title(fda_app* a)
{
	const fd_view* v = fda_active_view(a);
	char title[300];
	if (v != NULL)
	{
		char name[256];
		title_of(v, name, sizeof name);
		(void)snprintf(title, sizeof title, "%s - fast-draw", name);
	}
	else
	{
		(void)snprintf(title, sizeof title, "fast-draw");
	}
	(void)pf_window_set_title(FDA_WINDOW, dd_string_cstr(title));
}

static void sync_sidebar(fda_app* a)
{
	fda_sidebar_view* s = &a->sidebar;
	const fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return;
	}
	const fd_style style = fd_view_effective_style(v);
	s->tools[0].checked = v->tool.kind == FD_TOOL_SELECT ? 1u : 0u;
	s->tools[1].checked = v->tool.kind == FD_TOOL_TEXT ? 1u : 0u;
	s->filled.value = style.has_fill ? 1u : 0u;
	s->fill.value = fda_ui_colour(style.fill);
	s->gradient.value = style.gradient ? 1u : 0u;
	s->fill_end.value = fda_ui_colour(style.fill_end);
	s->direction.value = style.direction == FD_GRADIENT_RIGHT ? (uint32_t)FDA_ID_DIRECTION_RIGHT
	                                                          : (uint32_t)FDA_ID_DIRECTION_DOWN;
	s->stroked.value = style.has_line ? 1u : 0u;
	s->line.value = fda_ui_colour(style.line);
	s->width.value = (double)style.line_width;
	s->start_arrow.checked = style.start_arrow ? 1u : 0u;
	s->end_arrow.checked = style.end_arrow ? 1u : 0u;
	s->text_colour.value = fda_ui_colour(style.text_colour);
	s->font_size.value = (double)style.font_size;
	/* The style shown is the selection's where there is one, else what new shapes take. */
	ui_show(&s->view, FDA_ID_HINT, v->selection_count == 0);
	ui_update_view(&s->view);
}

static bool clipboard_has_text(const fda_app* a)
{
	/* A run nobody sees never reads the user's clipboard. */
	return !a->headless && !a->offscreen && (pf_clipboard_formats() & PF_CLIP_TEXT) != 0;
}

/* A native file dialog may be shown: none is open already, and someone is there to answer it - an agent's session out
   of sight has nobody, as libdesktop's own pickers find. */
static bool file_dialog_may_show(const fda_app* a)
{
	return !a->file_dialog_open && !(pf_agent_active() && a->offscreen);
}

/* Whether command id shows a file dialog for the active drawing v: Save does for a drawing with no file yet. */
static bool shows_file_dialog(const fd_view* v, uint32_t id)
{
	switch (id)
	{
	case FD_CMD_FILE_OPEN:
	case FD_CMD_FILE_SAVE_AS:
	case FD_CMD_FILE_EXPORT_PNG: return true;
	case FD_CMD_FILE_SAVE: return v != NULL && v->doc->path_len == 0;
	default: return false;
	}
}

static void commands_changed(fda_app* a)
{
	const fd_view* v = fda_active_view(a);
	const bool clip = clipboard_has_text(a);
	for (uint32_t id = 1; id <= (uint32_t)FDA_COMMAND_COUNT; ++id)
	{
		bool enabled = false;
		bool checked = false;
		switch (id)
		{
		case FD_CMD_FILE_NEW:
		case FD_CMD_APP_EXIT:
		case FD_CMD_APP_ABOUT:
		case FD_CMD_WINDOW_NEXT_TAB:
		case FD_CMD_WINDOW_PREV_TAB: enabled = true; break;
		case FD_CMD_VIEW_SIDEBAR:
			enabled = true;
			checked = a->sidebar_shown;
			break;
		default:
			if (v != NULL)
			{
				fd_view_command_state(v, (fd_command)id, clip, &enabled, &checked);
			}
			break;
		}
		uint8_t state = (uint8_t)((enabled ? 0u : (uint32_t)UI_COMMAND_DISABLED) |
		                          (checked ? (uint32_t)UI_COMMAND_CHECKED : 0u));
		if (!file_dialog_may_show(a) && shows_file_dialog(v, id))
		{
			state = (uint8_t)(state | UI_COMMAND_DISABLED);
		}
		if (id == (uint32_t)FD_CMD_FILE_PRINT)
		{
			if (!fd_print_available())
			{
				state = (uint8_t)(state | UI_COMMAND_HIDDEN);
			}
			else if (pf_agent_active() || a->file_dialog_open)
			{
				/* fd_print_document refuses the printer dialog in an agent's session, with nobody to answer it. */
				state = (uint8_t)(state | UI_COMMAND_DISABLED);
			}
		}
		a->command_states[id - 1] = state;
	}
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (w != NULL)
	{
		ui_commands_changed(w);
	}
}

void fda_refresh(fda_app* a)
{
	sync_tabs(a);
	sync_title(a);
	sync_sidebar(a);
	commands_changed(a);
	ui_update(&a->canvas.view, FDA_ID_CANVAS);
}

static uint32_t cursor_of(fd_cursor cursor)
{
	switch (cursor)
	{
	case FD_CURSOR_ARROW: return (uint32_t)UI_CURSOR_ARROW;
	case FD_CURSOR_TEXT: return (uint32_t)UI_CURSOR_TEXT;
	case FD_CURSOR_HAND: return (uint32_t)UI_CURSOR_MOVE;
	case FD_CURSOR_SIZE_V: return (uint32_t)UI_CURSOR_SIZE_V;
	case FD_CURSOR_SIZE_H: return (uint32_t)UI_CURSOR_SIZE_H;
	}
	return (uint32_t)UI_CURSOR_ARROW;
}

/* What the view asked for after a call: to be drawn again, the chrome refreshed, another pointer. */
static void after_view(fda_app* a, fd_view* v)
{
	if (v == NULL)
	{
		return;
	}
	const uint32_t cursor = cursor_of(v->cursor);
	if (v->dirty || cursor != a->canvas.canvas.cursor)
	{
		a->canvas.canvas.cursor = cursor;
		ui_update(&a->canvas.view, FDA_ID_CANVAS);
	}
	if (v->changed)
	{
		fda_refresh(a);
	}
	v->dirty = false;
	v->changed = false;
}

/* ---- Files -------------------------------------------------------------------------------------------------------- */

static const pf_file_filter fda_drawing_filters[] = {
	{DD_STR("fast-draw drawings (*.fdr)"), DD_STR("*.fdr")},
	{DD_STR("All files (*.*)"), DD_STR("*.*")},
};

static const pf_file_filter fda_png_filters[] = {
	{DD_STR("PNG images (*.png)"), DD_STR("*.png")},
	{DD_STR("All files (*.*)"), DD_STR("*.*")},
};

static bool ask_for(fda_app* a, uint32_t kind, uint64_t token, const char* title, dd_string name, bool png)
{
	if (a->headless)
	{
		return false;
	}
	if (a->file_dialog_open)
	{
		fda_report(a, "Another file dialog is open. Close it and try again.");
		return false;
	}
	if (!file_dialog_may_show(a))
	{
		fda_report(a, "Not shown, as nobody is there to answer it: the file dialog.");
		return false;
	}
	pf_file_dialog dialog;
	memset(&dialog, 0, sizeof dialog);
	dialog.kind = kind;
	dialog.flags = kind == (uint32_t)PF_DIALOG_OPEN ? (uint32_t)PF_DIALOG_MULTIPLE
	                                                : (uint32_t)PF_DIALOG_OVERWRITE_PROMPT;
	dialog.window = FDA_WINDOW;
	dialog.view = &a->canvas.view;
	dialog.token = token;
	dialog.generation = a->canvas.view.generation;
	dialog.title = dd_string_cstr(title);
	dialog.name = name;
	dialog.filters.p = png ? fda_png_filters : fda_drawing_filters;
	dialog.filters.len = 2;
	dialog.extension = png ? dd_string_cstr("png") : dd_string_cstr("fdr");
	const dd_status status = pf_file_dialog_show(&dialog);
	if (status == DD_UNSUPPORTED)
	{
		fda_report(a, "This system has no file dialog: name a drawing on the command line.");
	}
	else if (status == DD_LIMIT)
	{
		fda_report(a, "Another file dialog is open. Close it and try again.");
	}
	else if (status != DD_OK)
	{
		fda_report(a, "The file dialog could not be shown.");
	}
	else
	{
		a->file_dialog_open = true;
		commands_changed(a);
	}
	return status == DD_OK;
}

static void open_paths(fda_app* a, const pf_paths_block* paths)
{
	const size_t count = pf_paths_count(paths);
	for (size_t i = 0; i < count; ++i)
	{
		const dd_string path = pf_paths_at(paths, i);
		dd_error error;
		memset(&error, 0, sizeof error);
		if (fda_open_path(a, path, NULL, 0, &error) != DD_OK)
		{
			char message[FDA_LAST_MESSAGE];
			fda_error_message(dd_string_cstr("open"), path, &error, message, sizeof message);
			fda_report(a, message);
		}
	}
}

/* A copy of the drawing in tab index, as it is now, handed to a job that writes it. */
static dd_status submit_write(fda_app* a, fda_job_kind kind, int32_t index, dd_string path, ui_agent* agent,
                              ui_agent_job_id job, dd_error* error)
{
	if (index < 0 || (uint32_t)index >= a->count)
	{
		return dd_fail(error, DD_INVALID_ARGUMENT, dd_string_cstr("no drawing is open"));
	}
	const dd_status checked = check_job_path(path, error);
	if (checked != DD_OK)
	{
		return checked;
	}
	fd_view* v = a->views[index];
	/* A label being typed is part of what is written. */
	fd_view_end_editing(v);
	after_view(a, v);
	fda_job request;
	memset(&request, 0, sizeof request);
	request.kind = kind;
	request.key = a->keys[index];
	request.state = v->doc->state;
	request.agent = agent;
	request.agent_job = job;
	request.doc = fd_document_clone(v->doc);
	if (request.doc == NULL)
	{
		return dd_fail(error, DD_NO_MEMORY, dd_string_cstr("there is not enough memory"));
	}
	request.path_len = (uint32_t)path.len;
	memcpy(request.path, path.p, path.len);
	return fda_jobs_submit(&a->jobs, &request, error);
}

dd_status fda_save_path(fda_app* a, int32_t index, dd_string path, ui_agent* agent, ui_agent_job_id job,
                        dd_error* error)
{
	return submit_write(a, FDA_JOB_SAVE, index, path, agent, job, error);
}

dd_status fda_export_path(fda_app* a, int32_t index, dd_string path, ui_agent* agent, ui_agent_job_id job,
                          dd_error* error)
{
	return submit_write(a, FDA_JOB_EXPORT, index, path, agent, job, error);
}

/* A person's save of tab index to path, started: false, with why said, where it could not start. */
static bool save_to(fda_app* a, int32_t index, dd_string path)
{
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_save_path(a, index, path, NULL, 0, &error) != DD_OK)
	{
		char message[FDA_LAST_MESSAGE];
		fda_error_message(dd_string_cstr("save"), path, &error, message, sizeof message);
		fda_report(a, message);
		return false;
	}
	return true;
}

typedef enum fda_save_result
{
	FDA_SAVE_FAILED,
	FDA_SAVE_STARTED, /* written off the UI thread: drain_jobs hears when it is */
	FDA_SAVE_ASKED    /* the Save As dialog shows */
} fda_save_result;

static fda_save_result save_tab(fda_app* a, int32_t index, bool as, uint64_t token)
{
	fd_view* v = a->views[index];
	fd_view_end_editing(v);
	after_view(a, v);
	if (!as && v->doc->path_len != 0)
	{
		return save_to(a, index, fd_document_path(v->doc)) ? FDA_SAVE_STARTED : FDA_SAVE_FAILED;
	}
	char title[256];
	title_of(v, title, sizeof title);
	if (!ask_for(a, (uint32_t)PF_DIALOG_SAVE, token, "Save As", dd_string_cstr(title), false))
	{
		return FDA_SAVE_FAILED;
	}
	a->dialog_key = a->keys[index];
	return FDA_SAVE_ASKED;
}

static void export_tab(fda_app* a)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return;
	}
	fd_view_end_editing(v);
	after_view(a, v);
	char title[256];
	title_of(v, title, sizeof title);
	char* dot = strrchr(title, '.');
	if (dot != NULL && dot != title)
	{
		*dot = 0;
	}
	if (ask_for(a, (uint32_t)PF_DIALOG_SAVE, TOKEN_EXPORT, "Export as PNG", dd_string_cstr(title), true))
	{
		a->dialog_key = a->keys[a->active];
	}
}

static void export_to(fda_app* a, int32_t index, dd_string path)
{
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_export_path(a, index, path, NULL, 0, &error) != DD_OK)
	{
		fda_report(a, "Could not write the image.");
	}
}

static void print_tab(fda_app* a)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return;
	}
	fd_view_end_editing(v);
	after_view(a, v);
	if (a->headless)
	{
		return;
	}
	char title[256];
	title_of(v, title, sizeof title);
	dd_error error;
	memset(&error, 0, sizeof error);
	const dd_status status = fd_print_document(v->doc, dd_string_cstr(title), a->alloc, &error);
	if (status != DD_OK && status != DD_CANCELLED)
	{
		char message[FDA_LAST_MESSAGE];
		(void)snprintf(message, sizeof message, "Could not print %.180s.%s%.255s", title,
		               error.text[0] != 0 ? "\n\n" : "", error.text);
		fda_report(a, message);
	}
}

/* ---- Closing ------------------------------------------------------------------------------------------------------ */

static void continue_closing(fda_app* a);

static void end_closing(fda_app* a)
{
	a->closing = FDA_CLOSING_NONE;
	a->closing_key = 0;
	a->discarded_count = 0;
	a->closing_waits = false;
}

static void post_close_save_as(fda_app* a, uint64_t token)
{
	ui_view* canvas = &a->canvas.view;
	if (pf_post(canvas, token, canvas->generation, (dd_view_u8){0}) != DD_OK)
	{
		end_closing(a);
		fda_report(a, "Save As could not be started.");
	}
}

static uint32_t prompt_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	fda_app* a = (fda_app*)ctx;
	(void)reply;
	if (e->type == (uint16_t)UI_EV_PRESS)
	{
		if (e->id == FDA_ID_PROMPT_SAVE || e->id == FDA_ID_PROMPT_DISCARD || e->id == FDA_ID_PROMPT_CANCEL)
		{
			a->prompt.answer = e->id;
			ui_view_close(view);
			return UI_DONE;
		}
		return UI_DEFAULT;
	}
	if (e->type != (uint16_t)UI_EV_CLOSED)
	{
		return UI_DEFAULT;
	}
	/* Only now can the same prompt block be used for the next tab. A title-bar close has no button answer. */
	const int32_t index = index_of_key(a, a->closing_key);
	if (index < 0 || a->closing == FDA_CLOSING_NONE)
	{
		end_closing(a);
		return UI_DONE;
	}
	switch (a->prompt.answer)
	{
	case FDA_ID_PROMPT_SAVE:
		if (a->views[index]->doc->path_len == 0)
		{
			/* The UI has detached the prompt, but its native window keeps the owner disabled until the pass ends. */
			post_close_save_as(a, TOKEN_WAIT_FOR_PROMPT);
		}
		else if (save_tab(a, index, false, TOKEN_SAVE_CONTINUE) == FDA_SAVE_STARTED)
		{
			a->closing_waits = true;
		}
		else
		{
			end_closing(a);
		}
		return UI_DONE;
	case FDA_ID_PROMPT_DISCARD:
		if (a->closing == FDA_CLOSING_WINDOW)
		{
			a->discarded_keys[a->discarded_count++] = a->closing_key;
		}
		continue_closing(a);
		return UI_DONE;
	default: end_closing(a); return UI_DONE;
	}
}

/* Save changes to the drawing in the tab? Nobody is asked where nobody sees the window - a test, or an agent's
   session, which shows no prompt - and that keeps the drawing, as a question not answered does. */
static void ask_to_save(fda_app* a, int32_t index)
{
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (a->headless || a->agent || w == NULL)
	{
		end_closing(a);
		return;
	}
	char title[256];
	title_of(a->views[index], title, sizeof title);
	a->closing_key = a->keys[index];
	memset(&a->prompt, 0, sizeof a->prompt);
	set_view_header(&a->prompt.view, fda_prompt_def, (uint32_t)(sizeof fda_prompt_def / sizeof fda_prompt_def[0]),
	                (uint32_t)sizeof a->prompt, "prompt");
	(void)snprintf(a->prompt.text_buf, sizeof a->prompt.text_buf, "Save changes to %s?", title);
	ui_dialog_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.title = dd_string_cstr("fast-draw");
	desc.flags = UI_DIALOG_MODAL;
	if (ui_dialog_show(w, &a->prompt.view, prompt_heard, a, &desc) != DD_OK)
	{
		log_line("the prompt could not be shown");
		end_closing(a);
	}
}

static bool discard_approved(const fda_app* a, uint64_t key)
{
	for (uint32_t i = 0; i < a->discarded_count; ++i)
	{
		if (a->discarded_keys[i] == key)
		{
			return true;
		}
	}
	return false;
}

/* The next step of a close: the tab asked about goes, or the window's next modified drawing is asked about, or the
   window closes. */
static void continue_closing(fda_app* a)
{
	if (a->closing == FDA_CLOSING_TAB)
	{
		const int32_t index = index_of_key(a, a->closing_key);
		end_closing(a);
		remove_tab(a, index);
		return;
	}
	if (a->closing != FDA_CLOSING_WINDOW)
	{
		return;
	}
	for (uint32_t i = 0; i < a->count; ++i)
	{
		fd_view_cancel_drag(a->views[i]);
		fd_view_end_editing(a->views[i]);
		if (fd_document_modified(a->views[i]->doc) && !discard_approved(a, a->keys[i]))
		{
			activate(a, (int32_t)i);
			if (fda_jobs_saving(&a->jobs, a->keys[i]))
			{
				/* Once its save is written there may be nothing to ask. */
				a->closing_key = a->keys[i];
				a->closing_waits = true;
				return;
			}
			ask_to_save(a, (int32_t)i);
			return;
		}
	}
	end_closing(a);
	a->closing_now = true;
	(void)pf_window_close(FDA_WINDOW);
}

static void close_tab(fda_app* a, int32_t index)
{
	if (index < 0 || (uint32_t)index >= a->count || a->closing != FDA_CLOSING_NONE)
	{
		return;
	}
	fd_view* v = a->views[index];
	fd_view_cancel_drag(v);
	fd_view_end_editing(v);
	after_view(a, v);
	if (!fd_document_modified(v->doc))
	{
		remove_tab(a, index);
		return;
	}
	a->closing = FDA_CLOSING_TAB;
	a->closing_key = a->keys[index];
	if (fda_jobs_saving(&a->jobs, a->closing_key))
	{
		a->closing_waits = true;
		return;
	}
	ask_to_save(a, index);
}

/* A close that waited for a save to be written goes on: the tab goes, or is asked about again where it changed
   since, or the window's close takes its next step. */
static void resume_closing(fda_app* a)
{
	if (a->closing != FDA_CLOSING_TAB)
	{
		continue_closing(a);
		return;
	}
	const int32_t index = index_of_key(a, a->closing_key);
	if (index < 0)
	{
		end_closing(a);
	}
	else if (fd_document_modified(a->views[index]->doc))
	{
		ask_to_save(a, index);
	}
	else
	{
		continue_closing(a);
	}
}

static bool any_modified(const fda_app* a)
{
	for (uint32_t i = 0; i < a->count; ++i)
	{
		if (fd_document_modified(a->views[i]->doc))
		{
			return true;
		}
	}
	return false;
}

static void close_window(fda_app* a)
{
	if (a->closing != FDA_CLOSING_NONE)
	{
		return;
	}
	a->closing = FDA_CLOSING_WINDOW;
	continue_closing(a);
}

/* ---- Files read and written ---------------------------------------------------------------------------------------- */

/* A job done off the UI thread, applied on it: a read becomes a tab, a save marks its drawing saved at the state it
   copied - modified still by an edit made since - and a failure is said to whoever asked. True where the tabs
   changed. */
static bool apply_job(fda_app* a, fda_job* job)
{
	bool changed = false;
	const dd_string path = dd_string_make(job->path, job->path_len);
	if (job->status == DD_OK && job->kind == FDA_JOB_OPEN)
	{
		if (a->stopping || (job->agent != NULL && ui_agent_job_is_done(job->agent, job->agent_job)))
		{
			job->status = dd_fail(&job->error, DD_CANCELLED, dd_string_cstr("the open was cancelled"));
		}
		else if (a->count >= (uint32_t)FDA_TABS)
		{
			job->status = dd_fail(&job->error, DD_LIMIT,
			                      dd_string_cstr("no more drawings can be open at once: close one first"));
		}
		else
		{
			fd_document* doc = job->doc;
			job->doc = NULL;
			if (add_view(a, fd_view_create(a->alloc, doc)) == NULL)
			{
				job->status = dd_fail(&job->error, DD_NO_MEMORY, dd_string_cstr("no tab could be made for it"));
			}
			changed = true;
		}
	}
	else if (job->status == DD_OK && job->kind == FDA_JOB_SAVE)
	{
		const int32_t index = index_of_key(a, job->key);
		if (index >= 0)
		{
			fd_document_saved_to(a->views[index]->doc, path, job->state);
			changed = true;
		}
	}
	if (job->status != DD_OK)
	{
		if (job->agent == NULL)
		{
			char message[FDA_LAST_MESSAGE];
			if (job->kind == FDA_JOB_EXPORT)
			{
				(void)snprintf(message, sizeof message, "Could not write the image.");
			}
			else
			{
				fda_error_message(dd_string_cstr(job->kind == FDA_JOB_OPEN ? "open" : "save"), path, &job->error,
				                  message, sizeof message);
			}
			if (a->stopping)
			{
				log_line(message);
			}
			else
			{
				fda_report(a, message);
			}
		}
		if (job->kind == FDA_JOB_SAVE && a->closing_waits && job->key == a->closing_key)
		{
			/* The close that waited keeps the drawing its save could not write. */
			end_closing(a);
		}
	}
	fda_agent_job_done(a, job);
	fd_document_destroy(job->doc);
	job->doc = NULL;
	return changed;
}

/* The jobs done, applied in the order asked for; then a close that waited for a save goes on once none is left. */
static void drain_jobs(fda_app* a)
{
	bool changed = false;
	fda_job job;
	while (fda_jobs_take(&a->jobs, &job))
	{
		changed = apply_job(a, &job) || changed;
	}
	if (a->stopping)
	{
		return;
	}
	if (changed)
	{
		fda_refresh(a);
	}
	if (a->closing_waits && !fda_jobs_saving(&a->jobs, a->closing_key))
	{
		a->closing_waits = false;
		resume_closing(a);
	}
}

/* ---- The paper's colour ------------------------------------------------------------------------------------------- */

static uint32_t paper_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	fda_app* a = (fda_app*)ctx;
	(void)reply;
	if (e->type != (uint16_t)UI_EV_PRESS)
	{
		return UI_DEFAULT;
	}
	if (e->id == FDA_ID_PAPER_OK)
	{
		const int32_t index = index_of_key(a, a->paper_key);
		ui_view_close(view);
		if (index >= 0)
		{
			fd_document* d = a->views[index]->doc;
			fd_document_begin_change(d);
			fd_document_set_paper(d, fda_fd_colour(a->paper.colour.value));
			fd_document_commit_change(d);
			fda_refresh(a);
		}
		return UI_DONE;
	}
	if (e->id == FDA_ID_PAPER_CANCEL)
	{
		ui_view_close(view);
		return UI_DONE;
	}
	return UI_DEFAULT;
}

static void ask_paper(fda_app* a)
{
	ui_window* w = pf_window_ui(FDA_WINDOW);
	fd_view* v = fda_active_view(a);
	if (w == NULL || v == NULL || ui_view_shown(&a->paper.view))
	{
		return;
	}
	memset(&a->paper, 0, sizeof a->paper);
	set_view_header(&a->paper.view, fda_paper_def, (uint32_t)(sizeof fda_paper_def / sizeof fda_paper_def[0]),
	                (uint32_t)sizeof a->paper, "paper");
	a->paper.colour.value = fda_ui_colour(v->doc->paper);
	a->paper_key = a->keys[a->active];
	ui_dialog_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.title = dd_string_cstr("Paper Colour");
	desc.flags = UI_DIALOG_MODAL;
	if (ui_dialog_show(w, &a->paper.view, paper_heard, a, &desc) != DD_OK)
	{
		log_line("the paper's colour could not be asked for");
	}
}

/* ---- The clipboard ------------------------------------------------------------------------------------------------ */

static void copy_selection(fda_app* a, fd_view* v)
{
	fd_text text;
	fd_text_init(&text, a->alloc);
	fd_view_copy_text(v, &text);
	if (!text.failed && text.len != 0 && !a->headless)
	{
		pf_clip_data data;
		memset(&data, 0, sizeof data);
		data.text = fd_text_string(&text);
		if (pf_clipboard_set(&data) != DD_OK)
		{
			log_line("the clipboard could not be set");
		}
	}
	fd_text_free(&text);
}

static void paste(fda_app* a, fd_view* v)
{
	if (a->headless)
	{
		return;
	}
	dd_pack pack = dd_pack_alloc(a->alloc);
	const pf_text_block* block = NULL;
	if (pf_clipboard_text(&pack, &block) != DD_OK || block == NULL)
	{
		return;
	}
	(void)fd_view_paste_text(v, pf_text_string(block));
	if (pack.allocated)
	{
		dd_block_free(&block->header, a->alloc);
	}
}

/* ---- Commands ----------------------------------------------------------------------------------------------------- */

static void set_sidebar(fda_app* a, bool shown)
{
	ui_window* w = pf_window_ui(FDA_WINDOW);
	a->sidebar_shown = shown;
	if (w != NULL)
	{
		ui_window_show_slot(w, SLOT_SIDEBAR, shown);
	}
	commands_changed(a);
}

static uint32_t command_heard(fda_app* a, uint32_t id)
{
	fd_view* v = fda_active_view(a);
	if (v != NULL && v->captured)
	{
		fd_view_cancel_drag(v);
		after_view(a, v);
	}
	switch (id)
	{
	case FD_CMD_FILE_NEW: (void)fda_new_document(a); return UI_DONE;
	case FD_CMD_FILE_OPEN: ask_for(a, (uint32_t)PF_DIALOG_OPEN, TOKEN_OPEN, "Open", none(), false); return UI_DONE;
	case FD_CMD_FILE_CLOSE: close_tab(a, a->active); return UI_DONE;
	case FD_CMD_FILE_SAVE:
	case FD_CMD_FILE_SAVE_AS:
		if (v != NULL)
		{
			(void)save_tab(a, a->active, id == (uint32_t)FD_CMD_FILE_SAVE_AS, TOKEN_SAVE_AS);
		}
		return UI_DONE;
	case FD_CMD_FILE_EXPORT_PNG: export_tab(a); return UI_DONE;
	case FD_CMD_FILE_PRINT: print_tab(a); return UI_DONE;
	case FD_CMD_APP_EXIT: close_window(a); return UI_DONE;
	case FD_CMD_EDIT_CUT:
	case FD_CMD_EDIT_COPY:
		if (v != NULL && v->selection_count != 0)
		{
			if (id == (uint32_t)FD_CMD_EDIT_COPY || v->editing == 0)
			{
				copy_selection(a, v);
			}
			(void)fd_view_command(v, (fd_command)id);
			after_view(a, v);
		}
		return UI_DONE;
	case FD_CMD_EDIT_PASTE:
		if (v != NULL)
		{
			paste(a, v);
			after_view(a, v);
		}
		return UI_DONE;
	case FD_CMD_VIEW_PAPER_COLOUR: ask_paper(a); return UI_DONE;
	case FD_CMD_VIEW_SIDEBAR: set_sidebar(a, !a->sidebar_shown); return UI_DONE;
	case FD_CMD_WINDOW_NEXT_TAB: activate(a, fda_step_index(a->active, 1, (int32_t)a->count)); return UI_DONE;
	case FD_CMD_WINDOW_PREV_TAB: activate(a, fda_step_index(a->active, -1, (int32_t)a->count)); return UI_DONE;
	case FD_CMD_APP_ABOUT: show_message(a, "About fast-draw", fda_about); return UI_DONE;
	default:
		if (v != NULL && id > (uint32_t)FD_CMD_NONE && id < (uint32_t)FD_CMD_COUNT &&
		    fd_view_command(v, (fd_command)id))
		{
			after_view(a, v);
			return UI_DONE;
		}
		return UI_DEFAULT;
	}
}

/* ---- The views' callbacks ----------------------------------------------------------------------------------------- */

static uint32_t mods_of(uint16_t mods)
{
	uint32_t out = 0;
	if ((mods & UI_MOD_SHIFT) != 0)
	{
		out |= FD_SHIFT;
	}
	if ((mods & (UI_MOD_CTRL | UI_MOD_META)) != 0)
	{
		out |= FD_CONTROL;
	}
	if ((mods & UI_MOD_ALT) != 0)
	{
		out |= FD_ALT;
	}
	return out;
}

static fd_key key_of(uint16_t code)
{
	switch (code)
	{
	case UI_KEY_ESCAPE: return FD_KEY_ESCAPE;
	case UI_KEY_LEFT: return FD_KEY_LEFT;
	case UI_KEY_RIGHT: return FD_KEY_RIGHT;
	case UI_KEY_UP: return FD_KEY_UP;
	case UI_KEY_DOWN: return FD_KEY_DOWN;
	case UI_KEY_HOME: return FD_KEY_HOME;
	case UI_KEY_END: return FD_KEY_END;
	case UI_KEY_DELETE: return FD_KEY_DELETE;
	case UI_KEY_BACKSPACE: return FD_KEY_BACKSPACE;
	case UI_KEY_ENTER: return FD_KEY_ENTER;
	case UI_KEY_TAB: return FD_KEY_TAB;
	case UI_KEY_F1 + 1: return FD_KEY_F2;
	default: return FD_KEY_OTHER;
	}
}

/* A point in the canvas's dips as its pixels, which the view works in. */
static ld_point pixels_of(const ui_view* view, ld_pointf at)
{
	const double scale = view->scale > 0.0f ? (double)view->scale : 1.0;
	ld_point p;
	p.x = (int32_t)lround((double)at.x * scale);
	p.y = (int32_t)lround((double)at.y * scale);
	return p;
}

static uint32_t pointer_heard(fda_app* a, ui_view* view, const ui_input* in)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return UI_DEFAULT;
	}
	const ld_point at = pixels_of(view, in->at);
	const uint32_t mods = mods_of(in->mods);
	switch (in->kind)
	{
	case UI_IN_CAPTURE_LOST: fd_view_cancel_drag(v); break;
	case UI_IN_POINTER_MOVE: fd_view_mouse_move(v, at, mods); break;
	case UI_IN_POINTER_DOWN:
		if (in->button != (uint16_t)UI_POINTER_LEFT)
		{
			return UI_DEFAULT;
		}
		(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
		if (in->clicks >= 2)
		{
			fd_view_double_click(v, at, mods);
		}
		else
		{
			fd_view_left_down(v, at, mods);
		}
		break;
	case UI_IN_POINTER_UP:
		if (in->button != (uint16_t)UI_POINTER_LEFT)
		{
			return UI_DEFAULT;
		}
		fd_view_left_up(v, at, mods);
		break;
	case UI_IN_WHEEL:
	{
		const double scale = view->scale > 0.0f ? (double)view->scale : 1.0;
		uint32_t wheel_mods = mods;
		float delta = in->delta.y;
		if (delta == 0.0f && in->delta.x != 0.0f)
		{
			/* Sideways is Shift's scroll. */
			delta = in->delta.x;
			wheel_mods |= FD_SHIFT;
		}
		fd_view_wheel(v, at, (float)((double)delta * scale), (float)((double)WHEEL_NOTCH * scale), wheel_mods);
		break;
	}
	default: return UI_DEFAULT;
	}
	after_view(a, v);
	return UI_DONE;
}

static uint32_t key_heard(fda_app* a, const ui_event* e)
{
	const ui_input* in = &e->in.input;
	fd_view* v = fda_active_view(a);
	if (in->kind != (uint16_t)UI_IN_KEY_DOWN)
	{
		return UI_DEFAULT;
	}
	const uint16_t code = (uint16_t)(in->key & UI_KEY_MASK);
	const uint32_t mods = mods_of(in->mods);
	if (v != NULL && (!v->captured || code == UI_KEY_ESCAPE) && fd_view_key_down(v, key_of(code), mods))
	{
		after_view(a, v);
		return UI_DONE;
	}
	return UI_DEFAULT;
}

static uint32_t describe_canvas(fda_app* a, ui_reply* reply)
{
	ui_access_node node;
	char words[192];
	memset(&node, 0, sizeof node);
	node.key = 1;
	node.name = dd_string_cstr("Drawing");
	node.role = UI_ROLE_CANVAS;
	node.parent = UINT32_MAX;
	const fd_view* v = fda_active_view(a);
	if (v != NULL)
	{
		char title[128];
		title_of(v, title, sizeof title);
		(void)snprintf(words, sizeof words, "%s: %u shapes, %u selected", title, (unsigned)v->doc->count,
		               (unsigned)v->selection_count);
		node.value = dd_string_cstr(words);
		const double scale = a->canvas.view.scale > 0.0f ? (double)a->canvas.view.scale : 1.0;
		node.bounds.width = (float)((double)v->viewport.width / scale);
		node.bounds.height = (float)((double)v->viewport.height / scale);
	}
	(void)ui_reply_node(reply, &node);
	return UI_ANSWERED;
}

static void paint_canvas(fda_app* a, const ui_paint_event* paint)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return;
	}
	ld_size size;
	size.width = paint->pixels.right - paint->pixels.left;
	size.height = paint->pixels.bottom - paint->pixels.top;
	const double scale = paint->scale > 0.0f ? (double)paint->scale : 1.0;
	if (size.width != v->viewport.width || size.height != v->viewport.height || scale != v->dpi_scale)
	{
		fd_view_set_viewport(v, size, scale);
	}
	fd_view_paint(v, paint->rec, paint->pixels, paint->text, paint->scratch);
	v->dirty = false;
}

/* A file dialog's answer, for a showing of the canvas that is still the one that asked. */
static void dialog_answered(fda_app* a, const ui_posted* posted)
{
	if (posted->token == TOKEN_OPEN || posted->token == TOKEN_SAVE_AS || posted->token == TOKEN_SAVE_CONTINUE ||
	    posted->token == TOKEN_EXPORT)
	{
		/* The native dialog is gone, whether or not its answer is still wanted. */
		a->file_dialog_open = false;
		commands_changed(a);
	}
	if (posted->generation != a->canvas.view.generation)
	{
		/* A stale answer is dropped, but a close waiting on it ends, keeping the drawing, or no close could start. */
		if (posted->token == TOKEN_WAIT_FOR_PROMPT || posted->token == TOKEN_START_CLOSE_SAVE_AS ||
		    posted->token == TOKEN_SAVE_CONTINUE)
		{
			end_closing(a);
		}
		return;
	}
	const pf_paths_block* paths = pf_paths_check(posted->payload);
	const bool chosen = paths != NULL && (paths->flags & PF_PATHS_CANCELLED) == 0 && pf_paths_count(paths) != 0;
	const int32_t index = index_of_key(a, a->dialog_key);
	switch (posted->token)
	{
	case TOKEN_WAIT_FOR_PROMPT:
		/* Even if the first post arrived in the prompt's pass, this one arrives after its native window is gone. */
		post_close_save_as(a, TOKEN_START_CLOSE_SAVE_AS);
		return;
	case TOKEN_START_CLOSE_SAVE_AS:
	{
		const int32_t closing_index = index_of_key(a, a->closing_key);
		if (a->closing == FDA_CLOSING_NONE || closing_index < 0)
		{
			end_closing(a);
			return;
		}
		const fda_save_result result = save_tab(a, closing_index, false, TOKEN_SAVE_CONTINUE);
		if (result == FDA_SAVE_STARTED)
		{
			a->closing_waits = true;
		}
		else if (result == FDA_SAVE_FAILED)
		{
			end_closing(a);
		}
		return;
	}
	case TOKEN_OPEN:
		if (chosen)
		{
			open_paths(a, paths);
		}
		return;
	case TOKEN_SAVE_AS:
		if (chosen && index >= 0)
		{
			(void)save_to(a, index, pf_paths_at(paths, 0));
		}
		return;
	case TOKEN_SAVE_CONTINUE:
		if (chosen && index >= 0 && save_to(a, index, pf_paths_at(paths, 0)))
		{
			a->closing_waits = true;
		}
		else
		{
			end_closing(a);
		}
		return;
	case TOKEN_EXPORT:
		if (chosen && index >= 0)
		{
			export_to(a, index, pf_paths_at(paths, 0));
		}
		return;
	default: return;
	}
}

static uint32_t menu_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	(void)view;
	(void)reply;
	if (e->type == (uint16_t)UI_EV_COMMAND)
	{
		return command_heard((fda_app*)ctx, e->id);
	}
	return UI_DEFAULT;
}

static uint32_t tabs_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	fda_app* a = (fda_app*)ctx;
	(void)view;
	(void)reply;
	switch (e->type)
	{
	case UI_EV_SELECT:
		if (e->id == FDA_ID_TABS)
		{
			const int32_t by_key = index_of_key(a, e->item);
			activate(a, by_key >= 0 ? by_key : (int32_t)e->in.value);
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_CLOSE:
		if (e->id == FDA_ID_TABS)
		{
			close_tab(a, index_of_item(a, e->item));
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_MOVE:
		if (e->id == FDA_ID_TABS)
		{
			move_tab(a, index_of_item(a, e->item), e->in.value);
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_PRESS:
		if (e->id == FDA_ID_NEW_TAB)
		{
			(void)fda_new_document(a);
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_COMMAND: return command_heard(a, e->id);
	default: return UI_DEFAULT;
	}
}

static void style_changed(fda_app* a, uint32_t id, int64_t value, double number)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL)
	{
		return;
	}
	fd_style style = fd_view_effective_style(v);
	if (fda_style_change(&style, id, value, number))
	{
		fd_view_apply_style(v, &style);
		after_view(a, v);
		fda_refresh(a);
	}
}

static void tool_chosen(fda_app* a, uint32_t index)
{
	fd_view* v = fda_active_view(a);
	if (v == NULL || index >= (uint32_t)FDA_TOOL_COUNT)
	{
		return;
	}
	fd_tool tool;
	tool.kind = index == 0 ? FD_TOOL_SELECT : index == 1 ? FD_TOOL_TEXT : FD_TOOL_SHAPE;
	tool.shape = index >= 2 ? (fd_shape)(index - 2) : FD_SHAPE_RECTANGLE;
	fd_view_set_tool(v, tool);
	after_view(a, v);
	/* A stock toggle can flip its state even when the tool did not change. */
	sync_sidebar(a);
	(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
}

static void paint_shape_tile(fda_app* a, fd_shape shape, const ui_paint_event* paint)
{
	const fda_sidebar_view* s = &a->sidebar;
	const ui_control* tile = &s->shapes[shape].control;
	const ui_theme* theme = &s->palette_theme;
	const fd_view* v = fda_active_view(a);
	const bool active = v != NULL && v->tool.kind == FD_TOOL_SHAPE && v->tool.shape == shape;
	const uint32_t id = FDA_ID_SHAPE_FIRST + (uint32_t)shape;
	const bool hot = s->hot_shape == id;
	const bool pressed = s->pressed_shape == id;
	const ld_rect box = paint->pixels;
	const float scale = paint->scale;
	const int32_t radius = (int32_t)lroundf((float)theme->metrics.radius * scale);
	const ui_color ground = active    ? theme->accent
	                        : pressed ? theme->button_pressed
	                        : hot     ? theme->button_hover
	                                  : theme->button;
	draw_list_fill_rounded_rect(paint->rec, box, radius, ui_color_draw(ground));
	if ((tile->live & UI_FOCUSED) != 0)
	{
		const ld_rect ring = fd_rect_inflate(box, -1, -1);
		draw_list_stroke_rounded_rect(paint->rec, ring, radius, scale, ui_color_draw(theme->focus_ring));
	}

	fd_style style = fd_style_default();
	style.fill = fda_fd_colour(active ? theme->accent : theme->raised);
	style.line = fda_fd_colour(active ? theme->accent_text : theme->button_text);
	style.line_width = 1;
	style.end_arrow = shape == FD_SHAPE_ARROW;
	const fd_object preview = fd_object_make(shape, (ld_rect){-10, -7, 10, 7}, style);
	const fd_transform t = {1.5f * scale, ((float)box.left + (float)box.right) * 0.5f,
	                        ((float)box.top + (float)box.bottom) * 0.5f};
	fd_draw_object(paint->rec, &preview, t);
}

static void cancel_shape_press(fda_sidebar_view* s)
{
	if (s->pressed_shape != 0)
	{
		const uint32_t id = s->pressed_shape;
		s->pressed_shape = 0;
		s->dragging_shape = false;
		s->shapes[id - FDA_ID_SHAPE_FIRST].cursor = (uint32_t)UI_CURSOR_LINK;
		ui_update(&s->view, id);
	}
}

static void hover_shape(fda_sidebar_view* s, uint32_t id)
{
	const uint32_t previous = s->hot_shape;
	if (previous != id)
	{
		s->hot_shape = id;
		if (previous != 0)
		{
			ui_update(&s->view, previous);
		}
		if (id != 0)
		{
			ui_update(&s->view, id);
		}
	}
}

static uint32_t shape_pointer(fda_app* a, uint32_t id, const ui_input* in)
{
	fda_sidebar_view* s = &a->sidebar;
	const uint32_t index = id - FDA_ID_SHAPE_FIRST;
	ui_canvas_state* tile = &s->shapes[index];
	if (in->kind == (uint16_t)UI_IN_POINTER_MOVE)
	{
		hover_shape(s, tile->inside != 0 ? id : 0);
	}
	else if (in->kind == (uint16_t)UI_IN_POINTER_LEAVE && s->hot_shape == id)
	{
		hover_shape(s, 0);
	}
	if (in->kind == (uint16_t)UI_IN_CAPTURE_LOST)
	{
		cancel_shape_press(s);
		return UI_DONE;
	}
	if (in->kind == (uint16_t)UI_IN_POINTER_DOWN && in->button == (uint16_t)UI_POINTER_LEFT)
	{
		cancel_shape_press(s);
		s->pressed_shape = id;
		s->press_at = in->at;
		tile->cursor = (uint32_t)UI_CURSOR_MOVE;
		ui_update(&s->view, id);
		return UI_DONE;
	}
	if (s->pressed_shape != id || (in->kind != (uint16_t)UI_IN_POINTER_MOVE &&
	                               !(in->kind == (uint16_t)UI_IN_POINTER_UP && in->button == UI_POINTER_LEFT)))
	{
		return UI_DEFAULT;
	}
	const float threshold = (float)s->palette_theme.metrics.drag;
	s->dragging_shape = s->dragging_shape || fabsf(in->at.x - s->press_at.x) > threshold ||
	                    fabsf(in->at.y - s->press_at.y) > threshold;
	if (in->kind == (uint16_t)UI_IN_POINTER_MOVE)
	{
		return UI_DONE;
	}

	const bool dragged = s->dragging_shape;
	cancel_shape_press(s);
	const ld_rectf tile_bounds = tile->control.bounds;
	if (!dragged)
	{
		if (ld_rectf_contains((ld_rectf){0, 0, tile_bounds.width, tile_bounds.height}, in->at))
		{
			tool_chosen(a, id - FDA_ID_TOOL_FIRST);
		}
		return UI_DONE;
	}

	/* Capture keeps the pointer in the tile's coordinates even outside the sidebar. */
	const ui_view* drawing = &a->canvas.view;
	const ld_rectf canvas = a->canvas.canvas.control.bounds;
	const ld_pointf at = {in->at.x + tile_bounds.x + s->view.bounds.x - drawing->bounds.x - canvas.x,
	                      in->at.y + tile_bounds.y + s->view.bounds.y - drawing->bounds.y - canvas.y};
	fd_view* v = fda_active_view(a);
	if (v != NULL && ld_rectf_contains((ld_rectf){0, 0, canvas.width, canvas.height}, at))
	{
		fd_view_end_editing(v);
		fd_view_create_at(v, (fd_shape)index, pixels_of(drawing, at), mods_of(in->mods));
		after_view(a, v);
		(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
	}
	return UI_DONE;
}

static uint32_t sidebar_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	fda_app* a = (fda_app*)ctx;
	const bool shape = e->id >= FDA_ID_SHAPE_FIRST && e->id < FDA_ID_SHAPE_FIRST + FD_SHAPE_COUNT;
	switch (e->type)
	{
	case UI_EV_OPENED:
	case UI_EV_THEME: ui_theme_defaults(pf_system_appearance().dark, &a->sidebar.palette_theme); return UI_DONE;
	case UI_EV_CLOSED: cancel_shape_press(&a->sidebar); return UI_DONE;
	case UI_EV_FOCUS:
		if (e->in.value == 0)
		{
			cancel_shape_press(&a->sidebar);
			hover_shape(&a->sidebar, 0);
		}
		return UI_DEFAULT;
	case UI_EV_PAINT:
		if (shape)
		{
			paint_shape_tile(a, (fd_shape)(e->id - FDA_ID_SHAPE_FIRST), &e->in.paint);
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_POINTER: return shape ? shape_pointer(a, e->id, &e->in.input) : UI_DEFAULT;
	case UI_Q_TOOLTIP:
		if (shape)
		{
			(void)ui_reply_text(reply, ui_def_find(view, e->id)->text);
			return UI_ANSWERED;
		}
		return UI_DEFAULT;
	case UI_EV_KEY:
		if (e->in.input.kind == (uint16_t)UI_IN_KEY_DOWN)
		{
			const uint16_t key = (uint16_t)(e->in.input.key & UI_KEY_MASK);
			if (key == UI_KEY_ESCAPE && a->sidebar.pressed_shape != 0)
			{
				cancel_shape_press(&a->sidebar);
				return UI_DONE;
			}
			if (shape && (e->in.input.mods & (UI_MOD_MASK | UI_MOD_REPEAT)) == 0 &&
			    (key == UI_KEY_ENTER || key == UI_KEY_SPACE))
			{
				tool_chosen(a, e->id - FDA_ID_TOOL_FIRST);
				return UI_DONE;
			}
		}
		return UI_DEFAULT;
	case UI_EV_TOGGLE:
		if (e->id == FDA_ID_TOOL_FIRST || e->id == FDA_ID_TOOL_FIRST + 1u)
		{
			tool_chosen(a, e->id - FDA_ID_TOOL_FIRST);
			return UI_DONE;
		}
		style_changed(a, e->id, e->in.value, 0.0);
		return UI_DONE;
	case UI_EV_CHANGE:
	case UI_EV_COMMIT: style_changed(a, e->id, e->in.value, e->in.number); return UI_DONE;
	case UI_EV_COMMAND: return command_heard(a, e->id);
	default: return UI_DEFAULT;
	}
}

static uint32_t canvas_heard(void* ctx, ui_view* view, const ui_event* e, ui_reply* reply)
{
	fda_app* a = (fda_app*)ctx;
	fd_view* v = fda_active_view(a);
	switch (e->type)
	{
	case UI_EV_PAINT: paint_canvas(a, &e->in.paint); return UI_DONE;
	case UI_EV_KEY: return key_heard(a, e);
	case UI_EV_FOCUS:
		if (v != NULL && e->in.value == 0)
		{
			fd_view_cancel_drag(v);
			fd_view_end_editing(v);
			after_view(a, v);
		}
		return UI_DEFAULT;
	case UI_EV_TEXT:
		if (v != NULL && v->editing != 0)
		{
			fd_view_text(v, e->in.text);
			after_view(a, v);
			return UI_DONE;
		}
		return UI_DEFAULT;
	case UI_EV_POINTER: return e->id != 0 ? pointer_heard(a, view, &e->in.input) : UI_DEFAULT;
	case UI_EV_CONTEXT:
		if (v != NULL)
		{
			fd_view_context(v, pixels_of(view, e->in.point));
			after_view(a, v);
			(void)ui_menu_show(view, MENU_CONTEXT, FDA_ID_CANVAS, 0, e->in.point);
		}
		return UI_DONE;
	case UI_EV_COMMAND:
		/* The Delete accelerator edits the label when typed in the drawing, not when invoked from the menu. */
		if (e->id == FD_CMD_EDIT_CLEAR && e->via == UI_VIA_KEY && v != NULL && v->editing != 0 &&
		    fd_view_key_down(v, FD_KEY_DELETE, 0))
		{
			after_view(a, v);
			return UI_DONE;
		}
		return command_heard(a, e->id);
	case UI_EV_TIMER:
		/* A job's post missed - the canvas was not shown - is heard here. */
		drain_jobs(a);
		v = fda_active_view(a);
		if (v != NULL)
		{
			fd_view_caret_tick(v);
			after_view(a, v);
		}
		keep_focus(a);
		return UI_DONE;
	case UI_EV_OPENED:
		(void)ui_view_timer(view, FDA_CARET_TIMER, FDA_CARET_MS);
		keep_focus(a);
		return UI_DONE;
	case UI_EV_SCALE:
	case UI_EV_RESIZED: ui_update(view, FDA_ID_CANVAS); return UI_DONE;
	case UI_EV_POSTED:
		if (e->in.posted.token == (uint64_t)FDA_TOKEN_JOB_DONE)
		{
			drain_jobs(a);
			return UI_DONE;
		}
		dialog_answered(a, &e->in.posted);
		return UI_DONE;
	case UI_Q_SNAPSHOT: return describe_canvas(a, reply);
	case UI_Q_CLOSE:
		if (v != NULL)
		{
			fd_view_cancel_drag(v);
			fd_view_end_editing(v);
			after_view(a, v);
		}
		/* Nobody is asked where nobody sees the window: the end of a test, or of an agent's session, closes it. */
		if (a->closing_now || a->headless || a->agent || !any_modified(a))
		{
			return UI_DEFAULT;
		}
		close_window(a);
		ui_reply_bool(reply, false);
		return UI_ANSWERED;
	default: return UI_DEFAULT;
	}
}

/* ---- The run ------------------------------------------------------------------------------------------------------ */

static dd_status open_window(fda_app* a)
{
	pf_window_desc desc;
	memset(&desc, 0, sizeof desc);
	desc.title = dd_string_cstr("fast-draw");
	desc.size.width = WINDOW_WIDTH;
	desc.size.height = WINDOW_HEIGHT;
	desc.min_size.width = 1;
	desc.min_size.height = 1;
	desc.flags = a->headless ? (uint32_t)PF_WINDOW_OFFSCREEN : 0u;
	dd_status status = pf_window_open(FDA_WINDOW, &desc);
	if (status != DD_OK)
	{
		return status;
	}
	ui_window* w = pf_window_ui(FDA_WINDOW);
	if (w == NULL)
	{
		return DD_NOT_FOUND;
	}
	ui_window_set_slots(w, (ui_slot_list){fda_slots, sizeof fda_slots / sizeof fda_slots[0]});
	set_view_header(&a->menu.view, fda_menu_def, (uint32_t)(sizeof fda_menu_def / sizeof fda_menu_def[0]),
	                (uint32_t)sizeof a->menu, "menu");
	set_view_header(&a->sidebar.view, fda_sidebar_def, (uint32_t)(sizeof fda_sidebar_def / sizeof fda_sidebar_def[0]),
	                (uint32_t)sizeof a->sidebar, "sidebar");
	set_view_header(&a->tabs.view, fda_tabs_def, (uint32_t)(sizeof fda_tabs_def / sizeof fda_tabs_def[0]),
	                (uint32_t)sizeof a->tabs, "tabs");
	set_view_header(&a->canvas.view, fda_canvas_def, (uint32_t)(sizeof fda_canvas_def / sizeof fda_canvas_def[0]),
	                (uint32_t)sizeof a->canvas, "canvas");
	for (uint32_t i = 0; i < FD_SHAPE_COUNT; ++i)
	{
		a->sidebar.shapes[i].wants = (uint32_t)(UI_CANVAS_POINTER | UI_CANVAS_HOVER);
		a->sidebar.shapes[i].cursor = (uint32_t)UI_CURSOR_LINK;
	}
	a->canvas.canvas.wants = (uint32_t)(UI_CANVAS_POINTER | UI_CANVAS_HOVER | UI_CANVAS_WHEEL | UI_CANVAS_TEXT |
	                                    UI_CANVAS_SNAPSHOT);
	a->canvas.canvas.cursor = (uint32_t)UI_CURSOR_ARROW;
	status = ui_window_set_view(w, SLOT_MENU, &a->menu.view, menu_heard, a);
	if (status == DD_OK)
	{
		status = ui_window_set_view(w, SLOT_SIDEBAR, &a->sidebar.view, sidebar_heard, a);
	}
	if (status == DD_OK)
	{
		status = ui_window_set_view(w, SLOT_TABS, &a->tabs.view, tabs_heard, a);
	}
	if (status == DD_OK)
	{
		status = ui_window_set_view(w, SLOT_CANVAS, &a->canvas.view, canvas_heard, a);
	}
	if (status != DD_OK)
	{
		return status;
	}
	a->global_menu = (pf_capabilities() & PF_CAP_GLOBAL_MENU) != 0;
	if (a->global_menu)
	{
		ui_window_show_slot(w, SLOT_MENU, false);
	}
	(void)ui_focus(&a->canvas.view, FDA_ID_CANVAS);
	(void)ui_view_timer(&a->canvas.view, FDA_CARET_TIMER, FDA_CARET_MS);
	pf_window_info info;
	a->offscreen = a->headless ||
	               (pf_window_get(FDA_WINDOW, &info) == DD_OK && (info.flags & (uint32_t)PF_WINDOW_OFFSCREEN) != 0);
	return DD_OK;
}

/* Each drawing named on the command line in a tab of its own; one that cannot be read is said, and leaves its blank
   tab. None named: one blank drawing. */
static void open_command_line(fda_app* a, dd_view_string args)
{
	ui_agent_command_line line;
	memset(&line, 0, sizeof line);
	bool opened = false;
	for (size_t i = 1; i < args.len; ++i)
	{
		const dd_string arg = args.p[i];
		if (ui_agent_command_line_read(&line, arg) || same_letters(arg, "-test") || same_letters(arg, "/test"))
		{
			continue;
		}
		fd_view* v = fda_new_document(a);
		if (v == NULL)
		{
			break;
		}
		opened = true;
		dd_error error;
		memset(&error, 0, sizeof error);
		if (fd_document_load(v->doc, arg, &error) != DD_OK)
		{
			char message[FDA_LAST_MESSAGE];
			fda_error_message(dd_string_cstr("open"), arg, &error, message, sizeof message);
			fda_report(a, message);
		}
		v->changed = true;
		after_view(a, v);
	}
	if (!opened)
	{
		(void)fda_new_document(a);
	}
}

static dd_status app_start(void* ctx, const pf_start* start)
{
	fda_app* a = (fda_app*)ctx;
	const bool headless = a->headless;
	memset(a, 0, sizeof *a);
	a->headless = headless;
	a->alloc = pf_allocator();
	a->agent = start->agent;
	a->active = -1;
	a->next_key = first_tab_key;
	a->next_untitled = 1;
	a->sidebar_shown = true;
	for (size_t i = 1; i < start->args.len; ++i)
	{
		const dd_string arg = start->args.p[i];
		if (same_letters(arg, "-test") || same_letters(arg, "/test"))
		{
			a->headless = true;
		}
	}
	const dd_status status = open_window(a);
	if (status != DD_OK)
	{
		return status;
	}
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_jobs_start(&a->jobs, &a->canvas.view, a->alloc, &error) != DD_OK)
	{
		/* Each file is then read or written as it is asked for, on this thread. */
		log_line(error.text);
	}
	open_command_line(a, start->args);
	fda_refresh(a);
	return DD_OK;
}

static void app_stop(void* ctx)
{
	fda_app* a = (fda_app*)ctx;
	/* What waits to be written is written before the run ends; what waits to be read is not. */
	a->stopping = true;
	fda_jobs_stop(&a->jobs);
	drain_jobs(a);
	for (uint32_t i = 0; i < a->count; ++i)
	{
		fd_view_destroy(a->views[i]);
		a->views[i] = NULL;
	}
	a->count = 0;
	a->active = -1;
}

pf_config fda_config(const dd_allocator* alloc, dd_view_string args, bool headless)
{
	pf_config config;
	memset(&config, 0, sizeof config);
	/* A run nobody sees - -test, a test's - keeps no files: with no name, its log is in memory alone. */
	config.name = headless ? none() : dd_string_cstr("fast-draw");
	config.args = args;
	config.alloc = alloc;
	config.render = PF_RENDER_SOFTWARE_DEFAULT;
	config.ui = &fda_tables;
	config.agent = fda_agent_tables();
	config.steps_per_second = 0;
	app.headless = headless;
	return config;
}

pf_app fda_callbacks(void)
{
	pf_app callbacks;
	memset(&callbacks, 0, sizeof callbacks);
	callbacks.ctx = &app;
	callbacks.start = app_start;
	callbacks.stop = app_stop;
	return callbacks;
}
