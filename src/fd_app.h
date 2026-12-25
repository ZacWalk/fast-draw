/* fast-draw's window: its views, its state and what app.c and agent.c share. One window of libdesktop's views - the
   menu bar on top, where the system shows no menu bar of its own; the sidebar's tools and style controls down the
   left; the document tabs over the drawing; and the drawing itself, a canvas painted through draw's recorder. Each
   tab is an fd_view, which owns its document. */

#ifndef FAST_DRAW_FD_APP_H
#define FAST_DRAW_FD_APP_H

#include "dd.h"
#include "fd.h"
#include "libdesktop/platform.h"
#include "libdesktop/sys/sync.h"
#include "libdesktop/sys/tasks.h"
#include "libdesktop/ui.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum
{
	FDA_WINDOW = 1,                      /* the platform's key for the one window */
	FDA_TABS = 32,                       /* the drawings open at once */
	FDA_COMMAND_COUNT = 43,              /* the commands, ids 1 to 43: the fd_command values */
	FDA_TOOL_COUNT = 2 + FD_SHAPE_COUNT, /* Select, Text and the shapes */
	FDA_MESSAGE_TEXT = 2048,
	FDA_LAST_MESSAGE = 512,
	FDA_CARET_TIMER = 1,
	FDA_CARET_MS = 500,
	FDA_SIDEBAR_WIDTH = 236, /* dips */
	FDA_TAB_HEIGHT = 34,
	FDA_JOBS = 16,              /* the reads and writes waiting or under way at once */
	FDA_JOB_ANSWER = 16 * 1024, /* an agent's answer to a job: its words, and its structure, each */
	FDA_TOKEN_JOB_DONE = 64     /* the canvas's post when a job is done: above the file dialogs' tokens */
};

/* Control ids, each unique in its view. */
enum
{
	FDA_ID_MENU_BAR = 1,

	FDA_ID_TABS = 1,
	FDA_ID_NEW_TAB,

	FDA_ID_CANVAS = 1,

	FDA_ID_SHAPES_HEADING = 1,
	FDA_ID_FILL_HEADING,
	FDA_ID_FILLED,
	FDA_ID_FILL_COLOUR,
	FDA_ID_GRADIENT,
	FDA_ID_FILL_END,
	FDA_ID_DIRECTION,
	FDA_ID_DIRECTION_DOWN,
	FDA_ID_DIRECTION_RIGHT,
	FDA_ID_LINE_HEADING,
	FDA_ID_STROKED,
	FDA_ID_LINE_COLOUR,
	FDA_ID_WIDTH_LABEL,
	FDA_ID_WIDTH,
	FDA_ID_START_ARROW,
	FDA_ID_END_ARROW,
	FDA_ID_TEXT_HEADING,
	FDA_ID_TEXT_COLOUR_LABEL,
	FDA_ID_TEXT_COLOUR,
	FDA_ID_SIZE_LABEL,
	FDA_ID_FONT_SIZE,
	FDA_ID_HINT,
	FDA_ID_RULE_1,
	FDA_ID_RULE_2,
	FDA_ID_RULE_3,
	FDA_ID_SIDEBAR_SCROLL,
	FDA_ID_TOOL_FIRST = 100,                    /* Select, then Text */
	FDA_ID_SHAPE_FIRST = FDA_ID_TOOL_FIRST + 2, /* the fd_shape tiles in order */

	FDA_ID_MESSAGE_TEXT = 1,
	FDA_ID_MESSAGE_OK,

	FDA_ID_PROMPT_TEXT = 1,
	FDA_ID_PROMPT_SAVE,
	FDA_ID_PROMPT_DISCARD,
	FDA_ID_PROMPT_CANCEL,

	FDA_ID_PAPER_COLOUR = 1,
	FDA_ID_PAPER_OK,
	FDA_ID_PAPER_CANCEL
};

typedef struct fda_menu_view
{
	ui_view view;
	ui_menu_bar_state bar;
} fda_menu_view;

typedef struct fda_tabs_view
{
	ui_view view;
	ui_tabs_state tabs;
	ui_button_state add;
	ui_tab_item items[FDA_TABS];
} fda_tabs_view;

typedef struct fda_canvas_view
{
	ui_view view;
	ui_canvas_state canvas;
} fda_canvas_view;

typedef struct fda_sidebar_view
{
	ui_view view;
	ui_scroll_state scroll;
	ui_label_state shapes_heading;
	ui_button_state tools[2]; /* Select and Text */
	ui_canvas_state shapes[FD_SHAPE_COUNT];
	ui_theme palette_theme;
	uint32_t hot_shape;     /* control id, or 0 */
	uint32_t pressed_shape; /* control id, or 0 */
	ld_pointf press_at;
	bool dragging_shape;
	ui_separator_state rule_1;
	ui_label_state fill_heading;
	ui_check_state filled;
	ui_color_state fill;
	ui_check_state gradient;
	ui_color_state fill_end;
	ui_dropdown_state direction;
	ui_separator_state rule_2;
	ui_label_state line_heading;
	ui_check_state stroked;
	ui_color_state line;
	ui_label_state width_label;
	ui_number_state width;
	ui_button_state start_arrow;
	ui_button_state end_arrow;
	ui_separator_state rule_3;
	ui_label_state text_heading;
	ui_label_state text_colour_label;
	ui_color_state text_colour;
	ui_label_state size_label;
	ui_number_state font_size;
	ui_label_state hint;
} fda_sidebar_view;

typedef struct fda_message_view
{
	ui_view view;
	ui_label_state text;
	ui_button_state ok;
	char text_buf[FDA_MESSAGE_TEXT];
} fda_message_view;

typedef struct fda_prompt_view
{
	ui_view view;
	ui_label_state text;
	ui_button_state save;
	ui_button_state discard;
	ui_button_state cancel;
	uint32_t answer; /* button id, or 0 for dismissal without a button */
	char text_buf[FDA_LAST_MESSAGE];
} fda_prompt_view;

typedef struct fda_paper_view
{
	ui_view view;
	ui_color_state colour;
	ui_button_state ok;
	ui_button_state cancel;
} fda_paper_view;

/* What a Save changes prompt is closing. */
typedef enum fda_closing
{
	FDA_CLOSING_NONE,
	FDA_CLOSING_TAB,
	FDA_CLOSING_WINDOW
} fda_closing;

/* ---- Files off the UI thread ---------------------------------------------------------------------------------- */

typedef enum fda_job_kind
{
	FDA_JOB_OPEN = 1,
	FDA_JOB_SAVE,
	FDA_JOB_EXPORT
} fda_job_kind;

typedef enum fda_job_phase
{
	FDA_JOB_WAITING,
	FDA_JOB_WORKING,
	FDA_JOB_DONE
} fda_job_phase;

/* A read or a write of a file. While it works, the worker has doc, status and error; the UI thread has the rest. */
typedef struct fda_job
{
	uint64_t id;
	fda_job_kind kind;
	fda_job_phase phase;
	uint64_t key;    /* the tab a save or an export is of */
	uint64_t state;  /* the drawing's state when the copy a save writes was made */
	ui_agent* agent; /* the session whose job this answers; null for a person's */
	ui_agent_job_id agent_job;
	fd_document* doc; /* what an open reads into; the copy a save or an export writes */
	dd_status status;
	dd_error error;
	uint32_t path_len;
	uint8_t path[FD_PATH_TEXT];
} fda_job;

/* The jobs, in the order asked for, done one at a time by a strand on the pool's thread, each done job applied on
   the UI thread when the canvas hears FDA_TOKEN_JOB_DONE. The lock guards the ring of records and their phases. */
typedef struct fda_jobs
{
	sys_tasks* tasks; /* null: the pool did not start, and each job is done as it is asked for */
	sys_queue queue;
	sys_queue* queues[1];
	sys_strand strand;
	sys_task items[FDA_JOBS];
	ui_view* wake;
	const dd_allocator* alloc;
	sys_mutex lock;
	fda_job records[FDA_JOBS];
	uint32_t first;
	uint32_t count;
	uint64_t next_id;
} fda_jobs;

typedef struct fda_app
{
	const dd_allocator* alloc;
	bool headless; /* -test: out of sight, no files, no dialogs */
	bool agent;    /* an agent's session or a -tool: call */
	bool offscreen;
	bool global_menu;
	bool sidebar_shown;
	bool closing_now; /* the prompts are done: the window may close */
	bool stopping;    /* the run is ending: a job done now is not shown */

	fd_view* views[FDA_TABS];
	uint64_t keys[FDA_TABS]; /* each tab's key, as its ui_tab_item has it */
	uint32_t count;
	int32_t active; /* -1: none */
	uint64_t next_key;
	int32_t next_untitled;

	/* A Save changes prompt in progress: what it closes, and the tab it asks about. */
	fda_closing closing;
	uint64_t closing_key;
	uint64_t discarded_keys[FDA_TABS]; /* approvals for this Exit attempt, not changes to the drawings */
	uint32_t discarded_count;
	bool closing_waits; /* for the closing tab's save to be written: the close goes on when it is */

	/* The tab a file dialog's answer is for, and the tab the paper dialog colours: an agent may show the paper
	   dialog while a person's file dialog is open, so each keeps its own. */
	uint64_t dialog_key;
	uint64_t paper_key;
	/* A native file dialog is open, until its answer is heard: an agent's tools wait for it, as for the window's own
	   dialogs, and the commands that would show another are disabled. */
	bool file_dialog_open;

	uint8_t command_states[FDA_COMMAND_COUNT];

	fda_menu_view menu;
	fda_tabs_view tabs;
	fda_canvas_view canvas;
	fda_sidebar_view sidebar;
	fda_message_view message;
	fda_prompt_view prompt;
	fda_paper_view paper;

	fda_jobs jobs;
	/* An agent's answer to a job, made on the UI thread when the job is done. */
	uint8_t answer_text[FDA_JOB_ANSWER];
	uint8_t answer_json[FDA_JOB_ANSWER];
} fda_app;

typedef struct fda_heap_usage
{
	uint64_t live_bytes;
	uint64_t live_blocks;
	uint64_t peak_bytes;
	uint64_t refused;
} fda_heap_usage;

fda_app* fda_app_get(void);

/* ---- Pure rules, which the tests check ------------------------------------------------------------------------ */

/* The tab active after tab index of count (count before the close) is closed while active was: -1 when none is
   left. */
int32_t fda_close_index(int32_t index, int32_t active, int32_t count);
/* The tab delta steps from active, round the ends; active itself with fewer than two. */
int32_t fda_step_index(int32_t active, int32_t delta, int32_t count);
/* fd_colour to the controls' 0xAABBGGRR, opaque, and back. */
ui_color fda_ui_colour(fd_colour colour);
fd_colour fda_fd_colour(ui_color colour);
/* The sidebar's control id changed to the sidebar's value: the style it makes of style. False for an id that is not
   a style control. Picking a colour turns on what it colours. */
bool fda_style_change(fd_style* style, uint32_t id, int64_t value, double number);

/* ---- The window ----------------------------------------------------------------------------------------------- */

fd_view* fda_active_view(fda_app* a);
/* A blank drawing in a new tab, made active; null where no tab is left or the allocator refused. */
fd_view* fda_new_document(fda_app* a);
/* Reads a drawing off the UI thread into a new tab, made active once read: DD_OK while it is read, or the reason
   with the words in error, leaving no tab for it. A read that fails is reported when it is done - to the agent's job
   that waits on it, or to a person where agent is null. */
dd_status fda_open_path(fda_app* a, dd_string path, ui_agent* agent, ui_agent_job_id job, dd_error* error);
/* Writes a copy of the drawing in tab index, as it is now, to path off the UI thread - a save as .fdr, an export as
   a PNG: DD_OK while it is written, or the reason. A save marks the drawing saved at the state copied, once written. */
dd_status fda_save_path(fda_app* a, int32_t index, dd_string path, ui_agent* agent, ui_agent_job_id job,
                        dd_error* error);
dd_status fda_export_path(fda_app* a, int32_t index, dd_string path, ui_agent* agent, ui_agent_job_id job,
                          dd_error* error);
/* The tabs' titles, the window's, the sidebar's controls and the commands' states, after anything changed. */
void fda_refresh(fda_app* a);
/* Logged, where the agent reads it (log_read); shown in a dialog to a person. */
void fda_report(fda_app* a, const char* message);
/* One of the window's dialogs, or a native file dialog, shows: what the agent's tools wait out. */
bool fda_dialog_shown(const fda_app* a);
/* The "Could not <action> <file>.\n\n<detail>" a failed open or save says. */
void fda_error_message(dd_string action, dd_string path, const dd_error* error, char* out, size_t size);

pf_config fda_config(const dd_allocator* alloc, dd_view_string args, bool headless);
pf_app fda_callbacks(void);

const dd_allocator* fda_heap(void);
fda_heap_usage fda_heap_usage_now(void);

const ui_agent_app* fda_agent_tables(void);
/* Why the agent's tools that change a drawing or the tabs wait: a dialog shows, or a person's drag holds the active
   drawing's change open, which an edit would join and a new tab would cancel. Null when they need not. */
const char* fda_agent_refusal(fda_app* a);
/* The window as members of json's open object and as words, listing up to listed shapes. */
void fda_agent_view(fda_app* a, txt_json_writer* json, ld_string_buf* text, size_t listed);
/* Answers the agent's job a file job was for, once the job is applied: a read with the window, a write with its
   path, a failure with why. */
void fda_agent_job_done(fda_app* a, const fda_job* job);

/* ---- The jobs (jobs.c) ------------------------------------------------------------------------------------------ */

/* Starts the strand jobs run on, with a thread of the pool's, telling wake FDA_TOKEN_JOB_DONE as each is done: DD_OK,
   or why, and each job is then done as it is asked for. */
dd_status fda_jobs_start(fda_jobs* jobs, ui_view* wake, const dd_allocator* alloc, dd_error* error);
/* Stops the strand, then does what still waits on this thread: a save or an export asked for is written, and a read
   is cancelled. Every job is then done, for fda_jobs_take. */
void fda_jobs_stop(fda_jobs* jobs);
/* Asks for job: its kind, key, state, agent, agent_job, doc and path. The doc is the job's from now on, destroyed
   where the job is refused. DD_OK, or DD_LIMIT where FDA_JOBS wait already. */
dd_status fda_jobs_submit(fda_jobs* jobs, const fda_job* job, dd_error* error);
/* The oldest job, into out once it is done, with its doc, which the caller destroys; false while it is not done. */
bool fda_jobs_take(fda_jobs* jobs, fda_job* out);
/* The jobs not yet taken: all of them, the reads among them, and whether a save of the tab key is one. */
uint32_t fda_jobs_pending(fda_jobs* jobs);
uint32_t fda_jobs_opening(fda_jobs* jobs);
bool fda_jobs_saving(fda_jobs* jobs, uint64_t key);
/* Each job not yet taken, as the agent's busy hook says it: "saving <path>". */
void fda_jobs_busy(fda_jobs* jobs, ui_agent_list* out);

#endif
