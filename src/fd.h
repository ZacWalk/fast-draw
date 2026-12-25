/* fast-draw's model: shapes, styles, paths, objects, documents with their history, the .fdr format, the drawing of
   a page through draw's recorder, the interaction model a canvas drives, PNG export and printing. Nothing here knows
   a window: the tests drive all of it headlessly, and app.c binds it to the views UI.

   Document coordinates are 0.01-inch units with the origin at the page centre and y pointing up, so an object's
   position.top is normally greater than its position.bottom. Device coordinates are pixels, y down. */

#ifndef FAST_DRAW_FD_H
#define FAST_DRAW_FD_H

#include "dd.h"
#include "libdesktop/base/view.h"
#include "libdesktop/draw/list.h"
#include "libdesktop/draw/text_host.h"
#include "libdesktop/text/json.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* ---- Colours, shapes and styles ------------------------------------------------------------------------------- */

/* 0x00RRGGBB; alpha is added where it is drawn. */
typedef uint32_t fd_colour;

static inline fd_colour fd_rgb(uint32_t r, uint32_t g, uint32_t b)
{
	return (r << 16) | (g << 8) | b;
}

typedef enum fd_shape
{
	FD_SHAPE_RECTANGLE,
	FD_SHAPE_ROUND_RECT,
	FD_SHAPE_ELLIPSE,
	FD_SHAPE_DIAMOND,
	FD_SHAPE_TRIANGLE,
	FD_SHAPE_HEXAGON,
	FD_SHAPE_PARALLELOGRAM,
	FD_SHAPE_CHEVRON,
	FD_SHAPE_CYLINDER,
	FD_SHAPE_COMPONENT,
	FD_SHAPE_DOCUMENT,
	FD_SHAPE_NOTE,
	FD_SHAPE_CLOUD,
	FD_SHAPE_ACTOR,
	FD_SHAPE_LINE,
	FD_SHAPE_ARROW
} fd_shape;

enum
{
	FD_SHAPE_COUNT = 16
};

/* The name a document and the agent use: "rectangle", "roundRect". Out of range is the rectangle's. */
dd_string fd_shape_name(fd_shape kind);
/* The palette's word for it: "Rectangle", "Rounded", "Decision". */
dd_string fd_shape_label(fd_shape kind);
/* The kind named exactly, or fallback. */
fd_shape fd_shape_from_name(dd_string name, fd_shape fallback);
/* The kind named in any case, or false. */
bool fd_shape_from_name_nocase(dd_string name, fd_shape* out);
static inline bool fd_shape_linear(fd_shape kind)
{
	return kind == FD_SHAPE_LINE || kind == FD_SHAPE_ARROW;
}

typedef enum fd_gradient
{
	FD_GRADIENT_DOWN,
	FD_GRADIENT_RIGHT
} fd_gradient;

typedef struct fd_style
{
	bool has_fill;
	bool gradient;
	bool has_line;
	bool start_arrow;
	bool end_arrow;
	fd_gradient direction;
	fd_colour fill;
	fd_colour fill_end;
	fd_colour line;
	int32_t line_width; /* document units */
	fd_colour text_colour;
	int32_t font_size; /* points */
} fd_style;

enum
{
	FD_LINE_WIDTH_MAX = 50 /* the widest line the sidebar and the agent set, which a file keeps */
};

fd_style fd_style_default(void);
bool fd_style_equal(const fd_style* a, const fd_style* b);
/* Copies into target only the fields that differ between before and after: one sidebar control changed, the rest of
   a mixed selection keeps its own. */
void fd_style_apply_delta(const fd_style* before, const fd_style* after, fd_style* target);

/* "#rrggbb", written into out[8] with its terminator. */
void fd_colour_to_hex(fd_colour colour, char out[8]);
/* "#rrggbb" in either case, or fallback. */
fd_colour fd_colour_from_hex(dd_string text, fd_colour fallback);

/* ---- Geometry ------------------------------------------------------------------------------------------------- */

typedef struct fd_rectf
{
	float left;
	float top;
	float right;
	float bottom;
} fd_rectf;

ld_rect fd_rect_normalized(ld_rect r);
ld_rect fd_rect_inflate(ld_rect r, int32_t dx, int32_t dy);
ld_rect fd_rect_offset(ld_rect r, int32_t dx, int32_t dy);
bool fd_rect_equal(ld_rect a, ld_rect b);
fd_rectf fd_rectf_around(ld_pointf a, ld_pointf b);
fd_rectf fd_rectf_from_rect(ld_rect r);
ld_rect fd_rectf_to_rect(fd_rectf r); /* floors the top-left, ceils the bottom-right */
fd_rectf fd_rectf_inflate(fd_rectf r, float amount);

/* Document to device: x * scale + offset_x, offset_y - y * scale. */
typedef struct fd_transform
{
	float scale;
	float offset_x;
	float offset_y;
} fd_transform;

ld_pointf fd_to_device(fd_transform t, ld_point p);
ld_point fd_to_doc(fd_transform t, ld_pointf p);
float fd_to_device_length(fd_transform t, int32_t length);
fd_rectf fd_to_device_rect(fd_transform t, ld_rect r);

/* ---- Paths ---------------------------------------------------------------------------------------------------- */

/* Contours of flattened points, in device pixels: curves become points before anything is drawn, so what is drawn is
   what is hit tested. A path is bounded: a shape needs fewer than 450 points and 6 contours. What does not fit is
   left off, and overflow says so. */
enum
{
	FD_PATH_POINTS = 640,
	FD_PATH_CONTOURS = 16
};

typedef struct fd_contour
{
	uint32_t first;
	uint32_t count;
	bool closed;
} fd_contour;

typedef struct fd_path
{
	ld_pointf points[FD_PATH_POINTS];
	fd_contour contours[FD_PATH_CONTOURS];
	uint32_t point_count;
	uint32_t contour_count;
	bool overflow;
} fd_path;

void fd_path_clear(fd_path* p);
void fd_path_move_to(fd_path* p, ld_pointf point);
void fd_path_line_to(fd_path* p, ld_pointf point);
void fd_path_cubic_to(fd_path* p, ld_pointf c1, ld_pointf c2, ld_pointf end);
void fd_path_close(fd_path* p);
void fd_path_add_rect(fd_path* p, fd_rectf r);
void fd_path_add_round_rect(fd_path* p, fd_rectf r, float radius);
void fd_path_add_ellipse(fd_path* p, fd_rectf r);
void fd_path_add_polygon(fd_path* p, const ld_pointf* points, uint32_t count);
void fd_path_add_polyline(fd_path* p, const ld_pointf* points, uint32_t count);
/* No contour of two points or more. */
bool fd_path_empty(const fd_path* p);
fd_rectf fd_path_bounds(const fd_path* p);
/* Inside a closed contour, by the nonzero winding rule. */
bool fd_path_contains(const fd_path* p, ld_pointf point);
/* Within tolerance of an edge: how a line is hit. */
bool fd_path_near_edge(const fd_path* p, ld_pointf point, float tolerance);

/* The outline of a closed shape in bounds; a line or an arrow runs from bottom-left to top-right. */
void fd_build_shape_path(fd_shape kind, fd_rectf bounds, fd_path* out);
void fd_build_line_path(ld_pointf start, ld_pointf end, fd_path* out);
/* A filled triangle at tip pointing away from `from`, `size` long: three points into out. False where the line is
   too short to point anywhere. */
bool fd_build_arrow_head(ld_pointf tip, ld_pointf from, float size, ld_pointf out[3]);

/* ---- Objects -------------------------------------------------------------------------------------------------- */

/* A label is UTF-8, cut to FD_LABEL_CAPACITY bytes on a code point boundary. */
enum
{
	FD_LABEL_CAPACITY = 256
};

/* Coordinates a file or an agent may give are held within this many units of the origin, so inflating or offsetting
   one cannot overflow. */
enum
{
	FD_MAX_COORDINATE = 1000000
};

typedef struct fd_object
{
	uint64_t id; /* the document's; not saved, so a pasted copy is a new object; 0 is none */
	fd_shape kind;
	ld_rect position;
	fd_style style;
	uint32_t text_len;
	uint8_t text[FD_LABEL_CAPACITY];
} fd_object;

/* A rectangle with the default style and no label. */
fd_object fd_object_make(fd_shape kind, ld_rect position, fd_style style);
static inline dd_string fd_object_text(const fd_object* o)
{
	dd_string s = {o->text, o->text_len};
	return s;
}
/* Cut to FD_LABEL_CAPACITY on a code point boundary. */
void fd_object_set_text(fd_object* o, dd_string text);
bool fd_object_equal(const fd_object* a, const fd_object* b);

/* The outline in device pixels: a linear shape stays open. */
void fd_object_build_path(const fd_object* o, fd_transform t, fd_path* out);
/* Document bounds with the stroke and any arrow heads. */
ld_rect fd_object_bounds(const fd_object* o);
bool fd_object_hit_test(const fd_object* o, ld_point doc_point, int32_t tolerance);
/* Wholly inside doc_rect, compared edge by edge: a horizontal line is inside a band that holds it. */
bool fd_object_within(const fd_object* o, ld_rect doc_rect);
int32_t fd_object_handle_count(const fd_object* o);
ld_point fd_object_handle(const fd_object* o, int32_t index);
void fd_object_move_handle(fd_object* o, int32_t index, ld_point doc_point);
void fd_object_offset(fd_object* o, int32_t dx, int32_t dy);
/* The rectangle the label is laid out in, in device pixels. */
ld_rect fd_label_rect(const fd_object* o, fd_transform t);
/* Where a Shift-dragged corner handle goes to keep a square, pivoting on the corner opposite `handle` in start; an
   edge handle's target is returned as it is. */
ld_point fd_square_corner_target(ld_rect start, int32_t handle, ld_point target);
/* Arrow heads scale with the line. */
int32_t fd_arrow_size(const fd_style* style);

/* ---- JSON ----------------------------------------------------------------------------------------------------- */

/* Bytes grown from the application's allocator; a refusal sets failed and keeps what was written. */
typedef struct fd_text
{
	const dd_allocator* alloc;
	uint8_t* p;
	size_t len;
	size_t cap;
	bool failed;
} fd_text;

void fd_text_init(fd_text* t, const dd_allocator* alloc);
void fd_text_free(fd_text* t);
void fd_text_add(fd_text* t, dd_string s);
void fd_text_add_cstr(fd_text* t, const char* s);
static inline dd_string fd_text_string(const fd_text* t)
{
	dd_string s = {t->p, t->len};
	return s;
}

/* A pretty JSON writer, two spaces a level. */
enum
{
	FD_JSON_DEPTH = 16
};

typedef struct fd_json_out
{
	fd_text* text;
	int32_t depth;
	bool empty[FD_JSON_DEPTH]; /* the open level holds nothing yet */
	bool after_key;
} fd_json_out;

void fd_json_out_init(fd_json_out* w, fd_text* text);
void fd_json_object(fd_json_out* w);
void fd_json_end_object(fd_json_out* w);
void fd_json_array(fd_json_out* w);
void fd_json_end_array(fd_json_out* w);
void fd_json_key(fd_json_out* w, const char* key);
void fd_json_string(fd_json_out* w, dd_string value);
void fd_json_int(fd_json_out* w, int64_t value);
void fd_json_bool(fd_json_out* w, bool value);

/* A parsed document, its tree packed in one block from alloc. */
typedef struct fd_json_doc
{
	const txt_json* doc;
	const dd_allocator* alloc;
} fd_json_doc;

/* Parses text, a UTF-8 byte order mark skipped. The error says why, with the offset where the parser gave one. */
dd_status fd_json_parse(dd_string text, const dd_allocator* alloc, fd_json_doc* out, dd_error* error);
void fd_json_free(fd_json_doc* doc);
txt_json_node fd_json_member(const txt_json* doc, txt_json_node object, const char* name);
bool fd_json_get_bool(const txt_json* doc, txt_json_node object, const char* name, bool fallback);
/* A number rounded and held to int32_t's range; anything else is fallback. */
int32_t fd_json_get_int(const txt_json* doc, txt_json_node object, const char* name, int32_t fallback);
/* Empty where it is not a string. */
dd_string fd_json_get_string(const txt_json* doc, txt_json_node object, const char* name);

/* A style read with any field missing or malformed left as fallback's. Keys this version does not know - dash
   styles, joins, bold - are ignored. */
fd_style fd_style_from_json(const txt_json* doc, txt_json_node node, const fd_style* fallback);
void fd_style_to_json(const fd_style* style, fd_json_out* w);
void fd_object_to_json(const fd_object* o, fd_json_out* w);
/* Coordinates are held within a million units, so inflating one cannot overflow. */
fd_object fd_object_from_json(const txt_json* doc, txt_json_node node);
void fd_objects_to_json(const fd_object* objects, uint32_t count, fd_json_out* w);
/* An array of objects, into a block from alloc of *count objects, freed with fd_objects_free. Anything else is
   DD_MALFORMED, "expected an array of objects". */
dd_status fd_objects_from_json(const txt_json* doc, txt_json_node node, const dd_allocator* alloc, fd_object** out,
                               uint32_t* count, dd_error* error);
void fd_objects_free(const dd_allocator* alloc, fd_object* objects, uint32_t count);

/* ---- Documents ------------------------------------------------------------------------------------------------ */

enum
{
	FD_HISTORY = 128,              /* about how many edits can be walked back */
	FD_MAX_PAGE = 10000,           /* a page side read from a file is capped at 100" */
	FD_PATH_TEXT = 1024,           /* a document's path */
	FD_FORMAT_VERSION = 2,         /* the .fdr version written; a later one is refused */
	FD_MAX_FILE = 64 * 1024 * 1024 /* the largest file read: far more than any drawing needs */
};

typedef struct fd_snapshot
{
	fd_object* objects;
	uint32_t count;
	fd_colour paper;
	ld_size page;
	uint64_t state;
} fd_snapshot;

typedef struct fd_document
{
	const dd_allocator* alloc;
	fd_object* objects;
	uint32_t count;
	uint32_t capacity;
	fd_colour paper;
	ld_size page;
	uint64_t next_id;
	int32_t untitled; /* the number of "Untitled N" */
	int32_t change_depth;
	bool change_captured;
	/* Each edit gives the drawing a state not used before, and Undo and Redo bring back the states they restore: it
	   is modified while its state is not the one saved. */
	uint64_t state;
	uint64_t last_state;
	uint64_t saved_state;
	uint64_t change_state;
	fd_snapshot change_before;
	uint32_t path_len;
	uint8_t path[FD_PATH_TEXT];
	fd_snapshot undo[FD_HISTORY];
	fd_snapshot redo[FD_HISTORY];
	uint32_t undo_count;
	uint32_t redo_count;
} fd_document;

/* A blank Letter-landscape page, named "Untitled N" with the next N. Large: allocate it. */
void fd_document_init(fd_document* d, const dd_allocator* alloc);
void fd_document_fini(fd_document* d);
fd_document* fd_document_create(const dd_allocator* alloc);
void fd_document_destroy(fd_document* d);
/* The file name, or "Untitled N". */
void fd_document_title(const fd_document* d, ld_string_buf* out);
static inline dd_string fd_document_path(const fd_document* d)
{
	dd_string s = {d->path, d->path_len};
	return s;
}
/* Whether the drawing differs from the one saved; an edit undone is no longer a difference. */
static inline bool fd_document_modified(const fd_document* d)
{
	return d->state != d->saved_state;
}
/* The drawing as it was in state is the one saved: what a save wrote, or a new drawing's starting point. */
static inline void fd_document_mark_saved(fd_document* d, uint64_t state)
{
	d->saved_state = state;
}
/* Adds a copy with a new id, which it returns; 0 when the allocator refused. */
uint64_t fd_document_add(fd_document* d, const fd_object* o);
/* Adds copies of count objects in one change, all or none: true with *first the first's new id, the others' following
   it in order; false, leaving the document as it was, when the allocator refused. */
bool fd_document_add_all(fd_document* d, const fd_object* objects, uint32_t count, uint64_t* first);
int32_t fd_document_index(const fd_document* d, uint64_t id);
fd_object* fd_document_find(fd_document* d, uint64_t id);
bool fd_document_contains(const fd_document* d, uint64_t id);
void fd_document_remove(fd_document* d, uint64_t id);
/* The frontmost object hit, or 0. */
uint64_t fd_document_object_at(const fd_document* d, ld_point doc_point, int32_t tolerance);
void fd_document_move_to_front(fd_document* d, uint64_t id);
void fd_document_move_to_back(fd_document* d, uint64_t id);
void fd_document_move_forward(fd_document* d, uint64_t id);
void fd_document_move_backward(fd_document* d, uint64_t id);
void fd_document_set_paper(fd_document* d, fd_colour colour);
/* Ignores a side of zero or less, and the page it already has. */
void fd_document_set_page(fd_document* d, ld_size size);
/* Changes nest; the outermost takes a snapshot, which enters Undo only when the edit changes the drawing. */
void fd_document_begin_change(fd_document* d);
void fd_document_commit_change(fd_document* d);
/* Discards the open change and restores its starting snapshot, if captured. */
void fd_document_cancel_change(fd_document* d);
/* Discards an outermost change that edited nothing, as a change whose copy could not be made: no state is given the
   drawing, where a cancel would count as an edit. */
void fd_document_abandon_change(fd_document* d);
/* Refused while a change is open, and when the memory to keep the current objects for the other direction is. */
bool fd_document_undo(fd_document* d);
bool fd_document_redo(fd_document* d);
static inline bool fd_document_can_undo(const fd_document* d)
{
	return d->change_depth == 0 && d->undo_count != 0;
}
static inline bool fd_document_can_redo(const fd_document* d)
{
	return d->change_depth == 0 && d->redo_count != 0;
}
/* Reads an .fdr: its objects replace the document's, the history is cleared and the path taken. A failure leaves
   the document as it was, and says why. */
dd_status fd_document_load(fd_document* d, dd_string path, dd_error* error);
/* The document as .fdr text. */
void fd_document_write(const fd_document* d, fd_text* out);
/* Writes through a temporary beside the file, which replaces it; the path is taken and the drawing marked saved. */
dd_status fd_document_save(fd_document* d, dd_string path, dd_error* error);
/* What a save of d's state to path did, where the save ran on a copy: the path is taken, unless empty or too long,
   and the drawing is modified again only by an edit since state. */
void fd_document_saved_to(fd_document* d, dd_string path, uint64_t state);
/* A copy of the drawing without its history, from its allocator, for another thread to read; null where the
   allocator refused. */
fd_document* fd_document_clone(const fd_document* d);

/* Writes data to path through a temporary file beside it, which then replaces it. */
dd_status fd_write_file_atomic(dd_string path, dd_view_u8 data, dd_error* error);
/* The whole of a file, into a block from alloc of *size bytes; null for an empty one. A folder, a device or a pipe,
   and a file over FD_MAX_FILE, are refused with the reason, before anything is read. */
dd_status fd_read_file(dd_string path, const dd_allocator* alloc, uint8_t** out, size_t* size, dd_error* error);

/* ---- Drawing -------------------------------------------------------------------------------------------------- */

static inline draw_color fd_draw_colour(fd_colour c, uint32_t alpha)
{
	return draw_color_rgba8(c >> 16 & 0xFFu, c >> 8 & 0xFFu, c & 0xFFu, alpha);
}

/* Each closed contour a polygon filled and bordered as the style says; open contours stroked as capsules; arrow
   heads filled. */
void fd_draw_object(draw_recorder* rec, const fd_object* o, fd_transform t);
/* The font for an object's label at t. */
bool fd_label_font(draw_text_cache* text, const fd_object* o, fd_transform t, draw_font* out);
/* Every object, back to front, with its label laid out through text and scratch where provided. */
void fd_draw_objects(draw_recorder* rec, const fd_document* d, fd_transform t, draw_text_cache* text,
                     dd_arena* scratch);
/* A segment `width` wide with round ends, as one convex polygon: into out, which holds FD_CAPSULE_POINTS. */
enum
{
	FD_CAPSULE_POINTS = 130
};
uint32_t fd_capsule(ld_pointf from, ld_pointf to, float width, ld_pointf out[FD_CAPSULE_POINTS]);

/* The page alone, as an export or a print draws it: pixels page * dpi / 100 on a side, the paper's colour behind, and
   the labels set through text - null leaves them out. The image is BGRA8 in a block from alloc, freed with
   fd_image_free. */
typedef struct fd_image
{
	uint8_t* pixels;
	size_t size;
	int32_t width;
	int32_t height;
	size_t stride;
} fd_image;

dd_status fd_render_document(const fd_document* d, int32_t dpi, const draw_text_host* text, const dd_allocator* alloc,
                             fd_image* out, dd_error* error);
void fd_image_free(const dd_allocator* alloc, fd_image* image);
/* The image as PNG bytes into the writer. */
dd_status fd_encode_png(const fd_image* image, const dd_allocator* alloc, const dd_file_writer* out, dd_error* error);
/* Renders at dpi, the labels set through text, and writes the PNG through a temporary beside path. */
dd_status fd_export_png(const fd_document* d, dd_string path, int32_t dpi, const draw_text_host* text,
                        const dd_allocator* alloc, dd_error* error);

/* The system's text engine, for a page drawn away from the window - an export on a job's thread, a print - which has
   no window's text cache to draw its labels with. Fenced: text_win.c, text_linux.c, text_macos.c. */
dd_status fd_text_host_create(const dd_allocator* alloc, draw_text_host* out, dd_error* error);
void fd_text_host_destroy(draw_text_host* host, const dd_allocator* alloc);

/* ---- The interaction model ------------------------------------------------------------------------------------ */

typedef enum fd_command
{
	FD_CMD_NONE,
	FD_CMD_FILE_NEW,
	FD_CMD_FILE_OPEN,
	FD_CMD_FILE_CLOSE,
	FD_CMD_FILE_SAVE,
	FD_CMD_FILE_SAVE_AS,
	FD_CMD_FILE_EXPORT_PNG,
	FD_CMD_FILE_PRINT,
	FD_CMD_APP_EXIT,
	FD_CMD_EDIT_UNDO,
	FD_CMD_EDIT_REDO,
	FD_CMD_EDIT_CUT,
	FD_CMD_EDIT_COPY,
	FD_CMD_EDIT_PASTE,
	FD_CMD_EDIT_CLEAR,
	FD_CMD_EDIT_DUPLICATE,
	FD_CMD_EDIT_SELECT_ALL,
	FD_CMD_EDIT_TEXT,
	FD_CMD_VIEW_ZOOM_IN,
	FD_CMD_VIEW_ZOOM_OUT,
	FD_CMD_VIEW_ZOOM_ACTUAL,
	FD_CMD_VIEW_ZOOM_FIT,
	FD_CMD_VIEW_GRID,
	FD_CMD_VIEW_SNAP,
	FD_CMD_VIEW_PAPER_COLOUR,
	FD_CMD_PAGE_LETTER_LANDSCAPE,
	FD_CMD_PAGE_LETTER_PORTRAIT,
	FD_CMD_PAGE_A4_LANDSCAPE,
	FD_CMD_PAGE_A4_PORTRAIT,
	FD_CMD_PAGE_A3_LANDSCAPE,
	FD_CMD_VIEW_SIDEBAR,
	FD_CMD_OBJECT_FRONT,
	FD_CMD_OBJECT_BACK,
	FD_CMD_OBJECT_FORWARD,
	FD_CMD_OBJECT_BACKWARD,
	FD_CMD_ALIGN_LEFT,
	FD_CMD_ALIGN_CENTRE,
	FD_CMD_ALIGN_RIGHT,
	FD_CMD_ALIGN_TOP,
	FD_CMD_ALIGN_MIDDLE,
	FD_CMD_ALIGN_BOTTOM,
	FD_CMD_WINDOW_NEXT_TAB,
	FD_CMD_WINDOW_PREV_TAB,
	FD_CMD_APP_ABOUT,
	FD_CMD_CANCEL
} fd_command;

enum
{
	FD_CMD_COUNT = 45,
	FD_PAGE_SIZES = 5,
	FD_MINOR_GRID = 25, /* 0.25" */
	FD_MAJOR_GRID = 100,
	FD_DEFAULT_WIDTH = 150, /* an object placed by a click */
	FD_DEFAULT_HEIGHT = 100,
	FD_PAGE_MARGIN = 28, /* between the workspace's edge and the paper, in dips */
	FD_EXPORT_DPI = 150
};

/* Letter landscape and portrait, A4 landscape and portrait, A3 landscape, in document units. */
ld_size fd_page_size(int32_t index);

typedef enum fd_tool_kind
{
	FD_TOOL_SELECT,
	FD_TOOL_SHAPE,
	FD_TOOL_TEXT
} fd_tool_kind;

typedef struct fd_tool
{
	fd_tool_kind kind;
	fd_shape shape;
} fd_tool;

typedef enum fd_drag
{
	FD_DRAG_NONE,
	FD_DRAG_MOVE,
	FD_DRAG_RESIZE,
	FD_DRAG_BAND
} fd_drag;

/* The pointer's shape the view asks for. */
typedef enum fd_cursor
{
	FD_CURSOR_ARROW,
	FD_CURSOR_TEXT,
	FD_CURSOR_HAND,
	FD_CURSOR_SIZE_V,
	FD_CURSOR_SIZE_H
} fd_cursor;

/* Modifier bits a pointer or key event carries. */
enum
{
	FD_SHIFT = 1,
	FD_CONTROL = 2,
	FD_ALT = 4
};

typedef enum fd_key
{
	FD_KEY_OTHER,
	FD_KEY_ESCAPE,
	FD_KEY_LEFT,
	FD_KEY_RIGHT,
	FD_KEY_UP,
	FD_KEY_DOWN,
	FD_KEY_HOME,
	FD_KEY_END,
	FD_KEY_DELETE,
	FD_KEY_BACKSPACE,
	FD_KEY_ENTER,
	FD_KEY_TAB,
	FD_KEY_F2
} fd_key;

/* One drawing's tab: its document, selection, tool, zoom and scroll, and the drag in progress. Device coordinates
   here are the canvas's pixels; dpi_scale is pixels per dip. */
typedef struct fd_view
{
	fd_document* doc; /* owned */
	const dd_allocator* alloc;
	uint64_t* selection; /* the primary first */
	uint32_t selection_count;
	uint32_t selection_capacity;
	fd_style style; /* the defaults for new objects */
	fd_tool tool;
	float zoom;
	double dpi_scale;
	ld_size viewport;
	ld_size extent; /* the page and its margins, at the zoom */
	ld_point scroll;
	bool show_grid;
	bool snap;
	bool alt_held;
	bool shift_held;
	fd_drag drag;
	int32_t drag_handle;
	ld_point drag_origin;
	ld_rect drag_start;
	bool drag_change;
	uint64_t* drag_selection; /* a Ctrl-drag's originals, selected again when the drag is cancelled */
	uint32_t drag_selection_count;
	uint32_t drag_selection_capacity;
	bool captured;
	bool band_active;
	ld_rect band; /* device */
	uint64_t editing;
	uint32_t caret; /* a byte offset into the label being typed, on a code point boundary */
	bool text_change;
	bool caret_visible;
	/* What the window is to do: read and cleared by app.c after each call. */
	bool dirty;   /* draw it again */
	bool changed; /* the commands, the sidebar and the tab's title may have changed */
	fd_cursor cursor;
} fd_view;

/* Takes the document, which it destroys with itself; a null document makes a blank one. Null when the allocator
   refused. */
fd_view* fd_view_create(const dd_allocator* alloc, fd_document* doc);
void fd_view_destroy(fd_view* v);
void fd_view_set_viewport(fd_view* v, ld_size pixels, double dpi_scale);
fd_transform fd_view_transform(const fd_view* v);
ld_point fd_view_to_doc(const fd_view* v, ld_point device);
int32_t fd_view_hit_tolerance(const fd_view* v);
ld_point fd_view_snap(const fd_view* v, ld_point doc_point);
int32_t fd_view_handle_at(const fd_view* v, const fd_object* o, ld_point doc_point);

fd_object* fd_view_primary(const fd_view* v);
bool fd_view_is_selected(const fd_view* v, uint64_t id);
void fd_view_select(fd_view* v, uint64_t id, bool add);
void fd_view_select_all(fd_view* v);
void fd_view_clear_selection(fd_view* v);
void fd_view_delete_selection(fd_view* v);
/* Drops selected ids the document no longer holds, for when an edit outside the view removed them. */
void fd_view_drop_missing_selection(fd_view* v);
void fd_view_duplicate_selection(fd_view* v);
void fd_view_nudge_selection(fd_view* v, int32_t dx, int32_t dy);
void fd_view_align_selection(fd_view* v, fd_command command);
/* The primary's style, else the defaults for new objects. */
fd_style fd_view_effective_style(const fd_view* v);
/* Pushes only what changed from the effective style onto the selection and the defaults. */
void fd_view_apply_style(fd_view* v, const fd_style* style);
void fd_view_set_tool(fd_view* v, fd_tool tool);
/* A default-sized object of kind centred on a device point, selected: a palette's drop. */
void fd_view_create_at(fd_view* v, fd_shape kind, ld_point device, uint32_t mods);
/* Sets the primary's label as one undoable change. */
void fd_view_set_label(fd_view* v, dd_string text);

void fd_view_scroll_to(fd_view* v, ld_point scroll);
void fd_view_set_zoom(fd_view* v, float zoom, ld_point anchor);
void fd_view_zoom_by(fd_view* v, float factor);
void fd_view_zoom_to_fit(fd_view* v);
/* delta in pixels, positive scrolling further down (or right with Shift); with Control it zooms about point, by a
   step for each notch pixels. */
void fd_view_wheel(fd_view* v, ld_point point, float delta, float notch, uint32_t mods);

void fd_view_left_down(fd_view* v, ld_point point, uint32_t mods);
void fd_view_mouse_move(fd_view* v, ld_point point, uint32_t mods);
void fd_view_left_up(fd_view* v, ld_point point, uint32_t mods);
void fd_view_cancel_drag(fd_view* v);
void fd_view_double_click(fd_view* v, ld_point point, uint32_t mods);
/* Selects what a context menu at point is for. */
void fd_view_context(fd_view* v, ld_point point);
void fd_view_begin_editing(fd_view* v, uint64_t id);
void fd_view_end_editing(fd_view* v);
/* A code point typed: into the label being edited, Backspace deleting before the caret, Enter and Tab ending it. */
void fd_view_char(fd_view* v, uint32_t code_point);
/* Text typed, code point by code point. */
void fd_view_text(fd_view* v, dd_string text);
bool fd_view_key_down(fd_view* v, fd_key key, uint32_t mods);
void fd_view_caret_tick(fd_view* v);

/* The selection as JSON for the clipboard. */
void fd_view_copy_text(const fd_view* v, fd_text* out);
/* Objects from the clipboard, offset a grid step and selected, as one change; refused while a label is typed. */
bool fd_view_paste_text(fd_view* v, dd_string text);
/* The view's commands; false for the window's own. Copy and Cut leave the clipboard to the caller, which copies
   fd_view_copy_text first, and not for a Cut while a label is typed, which the view swallows. */
bool fd_view_command(fd_view* v, fd_command command);
void fd_view_command_state(const fd_view* v, fd_command command, bool clipboard_has_text, bool* enabled, bool* checked);

/* The workspace, the page with its grid, the objects, the selection, a band and the caret, inside pixels. */
void fd_view_paint(const fd_view* v, draw_recorder* rec, ld_rect pixels, draw_text_cache* text, dd_arena* scratch);

/* ---- Printing ------------------------------------------------------------------------------------------------- */

/* Whether this build prints: Windows' printer dialog, where there is one. */
bool fd_print_available(void);
/* Shows the printer dialog and prints the page fitted to the paper. */
dd_status fd_print_document(const fd_document* d, dd_string title, const dd_allocator* alloc, dd_error* error);

/* ---- UTF-8 ---------------------------------------------------------------------------------------------------- */

/* The code point boundary before or after a byte offset. */
uint32_t fd_utf8_previous(dd_string text, uint32_t at);
uint32_t fd_utf8_next(dd_string text, uint32_t at);
/* The longest prefix of at most cap bytes that ends on a code point boundary. */
size_t fd_utf8_fit(dd_string text, size_t cap);
/* Writes a code point's UTF-8 into out[4], giving its length; 0 for a surrogate or a value past U+10FFFF. */
uint32_t fd_utf8_encode(uint32_t code_point, uint8_t out[4]);
/* Decodes the code point at *at, moving past it; a malformed byte is U+FFFD and one byte. */
uint32_t fd_utf8_decode(dd_string text, size_t* at);
bool fd_string_equal_nocase(dd_string a, dd_string b);

#endif
