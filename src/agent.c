/* fast-draw's part of an agent's session: what it tells the model, and the tools it adds to the generic ones for what
   those cannot reach - opening and creating drawings, inspecting every shape's geometry and style, adding and updating
   shapes in undoable edits, saving .fdr files and exporting PNGs. */

#include "fd_app.h"

#include "libdesktop/text/json_write.h"

#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum
{
	MAX_SHAPES_BATCH = 200,
	LINE_BUF = 512,
	TITLE_BUF = 256
};

/* ---- What the model is told --------------------------------------------------------------------------------------- */

static const char fda_instructions[] =
	"fast-draw is a vector diagram and flowchart editor (.fdr JSON files, PNG export). Use open to open an existing "
	".fdr drawing, drawing_new to create a blank tab, drawing_inspect to read all shapes with their ids, coordinates "
	"and styles, shape_add to add one or many shapes/arrows in a single undoable step, shape_update to "
	"move/resize/relabel/restyle/reorder or delete a shape by id, drawing_save to save .fdr and drawing_export to "
	"render a clean PNG. Call help topic shapes for the 16 shape kinds and coordinate system.";

static const char overview_topic[] =
	"Diagramming in fast-draw over MCP:\n"
	"- open opens a .fdr file in a new tab; drawing_new creates a blank drawing tab.\n"
	"- drawing_inspect lists every shape's numeric id, shape kind, document bounds, label text, style and "
	"selection state, plus page size and paper colour.\n"
	"- shape_add adds one shape or an array of shapes/lines/arrows in one undoable edit (requires write).\n"
	"- shape_update moves, resizes, relabels, restyles, changes z-order, or deletes a shape by id (requires write).\n"
	"- drawing_save writes the active drawing as .fdr; drawing_export writes a PNG (both require write).\n"
	"- run_command runs edit_undo, edit_redo, edit_select_all, view_zoom_in, view_zoom_out, view_actual_size, etc.; "
	"screenshot captures the window.";

static const char shapes_topic[] =
	"Shape kinds (16 total):\n"
	"  Closed: rectangle, roundRect, ellipse, diamond, triangle, hexagon, parallelogram, chevron, cylinder,\n"
	"          component, document, note, cloud, actor\n"
	"  Linear: line, arrow\n"
	"Document coordinates are in 0.01-inch units with origin (0, 0) at the page centre and Y pointing UP\n"
	"(default landscape page is 1100 x 850: X in -550..550, Y in -425..425).\n"
	"For closed shapes pass centre (x, y) with width and height, or explicit left/top/right/bottom (top > bottom).\n"
	"For line/arrow pass x1/y1/x2/y2 (or left/top/right/bottom). Colours use '#rrggbb' or 'none'.";

/* ---- The tools' descriptions and schemas -------------------------------------------------------------------------- */

static const char open_description[] =
	"Opens a fast-draw drawing (.fdr) by its full path in a new tab, as File > Open does, and answers with the "
	"drawing the window then shows: its shapes, their labels and the selection.";

static const char open_schema[] = "{\"type\":\"object\",\"properties\":{"
								  "\"path\":{\"type\":\"string\",\"description\":\"The drawing's full path\"}"
								  "},\"required\":[\"path\"],\"additionalProperties\":false}";

static const char drawing_new_description[] =
	"Opens a new blank fast-draw drawing tab with optional page width/height (in 0.01-inch units, default 1100 x 850) "
	"and paper_colour ('#rrggbb', default '#ffffff').";

static const char drawing_new_schema[] =
	"{\"type\":\"object\",\"properties\":{"
	"\"width\":{\"type\":\"integer\",\"minimum\":100,\"maximum\":10000,\"description\":\"Page width in 0.01-inch "
	"units (default 1100)\"},"
	"\"height\":{\"type\":\"integer\",\"minimum\":100,\"maximum\":10000,\"description\":\"Page height in 0.01-inch "
	"units (default 850)\"},"
	"\"paper_colour\":{\"type\":\"string\",\"description\":\"Page background colour as #rrggbb (default #ffffff)\"}"
	"},\"additionalProperties\":false}";

static const char drawing_save_description[] =
	"Saves the active fast-draw drawing (.fdr JSON) to path (or its current path when omitted) without a file picker.";

static const char drawing_save_schema[] =
	"{\"type\":\"object\",\"properties\":{"
	"\"path\":{\"type\":\"string\",\"description\":\"Full path to save the .fdr file to (optional if the drawing "
	"already has a path)\"}"
	"},\"additionalProperties\":false}";

static const char drawing_export_description[] =
	"Renders the active drawing to a PNG file at path through fast-draw's vector renderer without a file picker.";

static const char drawing_export_schema[] =
	"{\"type\":\"object\",\"properties\":{"
	"\"path\":{\"type\":\"string\",\"minLength\":1,\"description\":\"Full path of the output .png file\"}"
	"},\"required\":[\"path\"],\"additionalProperties\":false}";

static const char drawing_inspect_description[] =
	"Returns the active drawing's page size, paper colour, path, modified state, and every shape's numeric id, kind, "
	"document bounds (left, top, right, bottom in 0.01-inch units, origin at centre, Y up), text label, selection "
	"state and full style.";

static const char drawing_inspect_schema[] = "{\"type\":\"object\",\"additionalProperties\":false}";

static const char shape_add_description[] =
	"Adds one or more shapes, lines or arrows to the active drawing in a single undoable edit. Pass an array of shape "
	"specs in shapes (or single-shape fields directly). Coordinates are 0.01-inch document units (origin at page "
	"centre, Y up): use x/y/width/height for closed shapes, x1/y1/x2/y2 for lines/arrows, or left/top/right/bottom "
	"for either. Returns the created shape ids.";

static const char shape_add_schema[] =
	"{\"type\":\"object\",\"properties\":{"
	"\"shapes\":{\"type\":\"array\",\"minItems\":1,\"maxItems\":200,\"items\":{\"type\":\"object\",\"properties\":{"
	"\"shape\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{\"type\":\"number\"},"
	"\"width\":{\"type\":\"number\"},\"height\":{\"type\":\"number\"},\"x1\":{\"type\":\"number\"},"
	"\"y1\":{\"type\":\"number\"},\"x2\":{\"type\":\"number\"},\"y2\":{\"type\":\"number\"},"
	"\"left\":{\"type\":\"number\"},\"top\":{\"type\":\"number\"},\"right\":{\"type\":\"number\"},"
	"\"bottom\":{\"type\":\"number\"},\"text\":{\"type\":\"string\"},\"fill\":{\"type\":\"string\"},"
	"\"fill_end\":{\"type\":\"string\"},\"gradient_direction\":{\"type\":\"string\",\"enum\":[\"down\",\"right\"]},"
	"\"line\":{\"type\":\"string\"},\"line_width\":{\"type\":\"integer\"},"
	"\"start_arrow\":{\"type\":\"boolean\"},\"end_arrow\":{\"type\":\"boolean\"},"
	"\"text_colour\":{\"type\":\"string\"},\"font_size\":{\"type\":\"integer\"}"
	"},\"required\":[\"shape\"],\"additionalProperties\":false}},"
	"\"shape\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{\"type\":\"number\"},"
	"\"width\":{\"type\":\"number\"},\"height\":{\"type\":\"number\"},\"x1\":{\"type\":\"number\"},"
	"\"y1\":{\"type\":\"number\"},\"x2\":{\"type\":\"number\"},\"y2\":{\"type\":\"number\"},"
	"\"left\":{\"type\":\"number\"},\"top\":{\"type\":\"number\"},\"right\":{\"type\":\"number\"},"
	"\"bottom\":{\"type\":\"number\"},\"text\":{\"type\":\"string\"},\"fill\":{\"type\":\"string\"},"
	"\"fill_end\":{\"type\":\"string\"},\"gradient_direction\":{\"type\":\"string\",\"enum\":[\"down\",\"right\"]},"
	"\"line\":{\"type\":\"string\"},\"line_width\":{\"type\":\"integer\"},"
	"\"start_arrow\":{\"type\":\"boolean\"},\"end_arrow\":{\"type\":\"boolean\"},"
	"\"text_colour\":{\"type\":\"string\"},\"font_size\":{\"type\":\"integer\"}"
	"},\"additionalProperties\":false}";

static const char shape_update_description[] =
	"Updates an existing shape by id inside an undoable edit: translate by dx/dy, set new bounds (x/y/width/height, "
	"x1/y1/x2/y2, or left/top/right/bottom), change shape kind, text, style, z_order (front/back/forward/backward), or "
	"delete=true.";

static const char shape_update_schema[] =
	"{\"type\":\"object\",\"properties\":{"
	"\"id\":{\"type\":\"integer\",\"minimum\":1,\"description\":\"Shape id from drawing_inspect or shape_add\"},"
	"\"delete\":{\"type\":\"boolean\",\"description\":\"Remove the shape\"},"
	"\"dx\":{\"type\":\"number\"},\"dy\":{\"type\":\"number\"},"
	"\"shape\":{\"type\":\"string\"},\"x\":{\"type\":\"number\"},\"y\":{\"type\":\"number\"},"
	"\"width\":{\"type\":\"number\"},\"height\":{\"type\":\"number\"},\"x1\":{\"type\":\"number\"},"
	"\"y1\":{\"type\":\"number\"},\"x2\":{\"type\":\"number\"},\"y2\":{\"type\":\"number\"},"
	"\"left\":{\"type\":\"number\"},\"top\":{\"type\":\"number\"},\"right\":{\"type\":\"number\"},"
	"\"bottom\":{\"type\":\"number\"},\"text\":{\"type\":\"string\"},\"fill\":{\"type\":\"string\"},"
	"\"fill_end\":{\"type\":\"string\"},\"gradient_direction\":{\"type\":\"string\",\"enum\":[\"down\",\"right\"]},"
	"\"line\":{\"type\":\"string\"},\"line_width\":{\"type\":\"integer\"},"
	"\"start_arrow\":{\"type\":\"boolean\"},\"end_arrow\":{\"type\":\"boolean\"},"
	"\"text_colour\":{\"type\":\"string\"},\"font_size\":{\"type\":\"integer\"},"
	"\"z_order\":{\"type\":\"string\",\"enum\":[\"front\",\"back\",\"forward\",\"backward\"]}"
	"},\"required\":[\"id\"],\"additionalProperties\":false}";

/* ---- Small things ------------------------------------------------------------------------------------------------- */

static dd_string cstr(const char* s)
{
	return dd_string_cstr(s);
}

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

static void fail(ui_agent_call* call, const char* why)
{
	ui_agent_result_fail(ui_agent_call_result(call), cstr(why));
}

const char* fda_agent_refusal(fda_app* a)
{
	if (fda_dialog_shown(a))
	{
		return "A dialog is open: dismiss it first.";
	}
	const fd_view* v = fda_active_view(a);
	if (v != NULL && v->captured)
	{
		return "The drawing is being dragged: try again when it is released.";
	}
	return NULL;
}

static bool refused_busy(fda_app* a, ui_agent_call* call)
{
	const char* why = fda_agent_refusal(a);
	if (why == NULL)
	{
		return false;
	}
	fail(call, why);
	return true;
}

/* The job a file's read or write answers, which the call waits on: 0, with the call failed, where the session's jobs
   are all running. */
static ui_agent_job_id start_job(ui_agent_call* call)
{
	const ui_agent_job_id job = ui_agent_job_start(ui_agent_call_agent(call), ui_agent_call_tool(call));
	if (job == 0)
	{
		fail(call, "Too many jobs are running: wait for one to finish.");
	}
	return job;
}

/* A job whose read or write was refused before it started, ended with why. */
static void end_job(ui_agent* agent, ui_agent_job_id job, const char* why)
{
	uint8_t text[LINE_BUF + FD_PATH_TEXT];
	uint8_t json[16];
	ui_agent_result r;
	ui_agent_result_init(&r, dd_slice_u8_make(text, sizeof text), dd_slice_u8_make(json, sizeof json));
	ui_agent_result_fail(&r, cstr(why));
	ui_agent_job_complete(agent, job, &r);
}

static int32_t round_i32(double value)
{
	if (value >= (double)INT32_MAX)
	{
		return INT32_MAX;
	}
	if (value <= (double)INT32_MIN)
	{
		return INT32_MIN;
	}
	return (int32_t)lround(value);
}

static int32_t clamp_i32(int32_t value, int32_t low, int32_t high)
{
	return value < low ? low : (value > high ? high : value);
}

/* A file's coordinates are held within FD_MAX_COORDINATE; an agent's are too, so the model's arithmetic cannot
   overflow. */
static void hold_within_limit(ld_rect* r)
{
	r->left = clamp_i32(r->left, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
	r->top = clamp_i32(r->top, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
	r->right = clamp_i32(r->right, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
	r->bottom = clamp_i32(r->bottom, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
}

/* A shape centred on (x, y): half sides of at least 1, and the centre and half sides held so no edge overflows. */
static void centred_bounds(ld_rect* out, int32_t x, int32_t y, int32_t w, int32_t h)
{
	const int32_t hw = clamp_i32(w / 2, 1, FD_MAX_COORDINATE);
	const int32_t hh = clamp_i32(h / 2, 1, FD_MAX_COORDINATE);
	const int32_t cx = clamp_i32(x, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
	const int32_t cy = clamp_i32(y, -FD_MAX_COORDINATE, FD_MAX_COORDINATE);
	out->left = cx - hw;
	out->top = cy + hh;
	out->right = cx + hw;
	out->bottom = cy - hh;
}

static bool json_number(const txt_json* doc, txt_json_node obj, const char* name, int32_t* out)
{
	const txt_json_node m = fd_json_member(doc, obj, name);
	if (m == TXT_JSON_NONE || txt_json_kind_of(doc, m) != TXT_JSON_NUMBER)
	{
		return false;
	}
	*out = round_i32(txt_json_get_double(doc, m));
	return true;
}

static bool json_string(const txt_json* doc, txt_json_node obj, const char* name, dd_string* out)
{
	const txt_json_node m = fd_json_member(doc, obj, name);
	if (m == TXT_JSON_NONE || txt_json_kind_of(doc, m) != TXT_JSON_STRING)
	{
		return false;
	}
	*out = txt_json_string(doc, m);
	return true;
}

static bool json_flag(const txt_json* doc, txt_json_node obj, const char* name, bool* out)
{
	const txt_json_node m = fd_json_member(doc, obj, name);
	if (m == TXT_JSON_NONE)
	{
		return false;
	}
	const txt_json_kind k = txt_json_kind_of(doc, m);
	if (k == TXT_JSON_TRUE)
	{
		*out = true;
		return true;
	}
	if (k == TXT_JSON_FALSE)
	{
		*out = false;
		return true;
	}
	return false;
}

static bool call_int(const ui_agent_call* call, const char* name, int32_t* out)
{
	double v = 0.0;
	if (!ui_agent_arg_number(call, cstr(name), &v))
	{
		return false;
	}
	*out = round_i32(v);
	return true;
}

static void apply_colour_field(dd_string text, bool* has_colour, fd_colour* colour)
{
	if (fd_string_equal_nocase(text, cstr("none")))
	{
		*has_colour = false;
		return;
	}
	*has_colour = true;
	*colour = fd_colour_from_hex(text, *colour);
}

static bool read_bounds_json(const txt_json* doc, txt_json_node obj, bool linear, ld_rect* out, const char** why)
{
	int32_t left = 0;
	int32_t top = 0;
	int32_t right = 0;
	int32_t bottom = 0;
	if (json_number(doc, obj, "left", &left) && json_number(doc, obj, "top", &top) &&
	    json_number(doc, obj, "right", &right) && json_number(doc, obj, "bottom", &bottom))
	{
		out->left = left;
		out->top = top;
		out->right = right;
		out->bottom = bottom;
		return true;
	}
	if (json_number(doc, obj, "x1", &left) && json_number(doc, obj, "y1", &top) &&
	    json_number(doc, obj, "x2", &right) && json_number(doc, obj, "y2", &bottom))
	{
		out->left = left;
		out->top = top;
		out->right = right;
		out->bottom = bottom;
		return true;
	}
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;
	if (json_number(doc, obj, "x", &x) && json_number(doc, obj, "y", &y) && json_number(doc, obj, "width", &w) &&
	    json_number(doc, obj, "height", &h))
	{
		centred_bounds(out, x, y, w, h);
		return true;
	}
	*why = linear ? "provide x1/y1/x2/y2 or left/top/right/bottom for a line or arrow"
	              : "provide x/y/width/height or left/top/right/bottom for a shape";
	return false;
}

static bool read_bounds_call(const ui_agent_call* call, bool linear, ld_rect* out, const char** why)
{
	int32_t left = 0;
	int32_t top = 0;
	int32_t right = 0;
	int32_t bottom = 0;
	if (call_int(call, "left", &left) && call_int(call, "top", &top) && call_int(call, "right", &right) &&
	    call_int(call, "bottom", &bottom))
	{
		out->left = left;
		out->top = top;
		out->right = right;
		out->bottom = bottom;
		return true;
	}
	if (call_int(call, "x1", &left) && call_int(call, "y1", &top) && call_int(call, "x2", &right) &&
	    call_int(call, "y2", &bottom))
	{
		out->left = left;
		out->top = top;
		out->right = right;
		out->bottom = bottom;
		return true;
	}
	int32_t x = 0;
	int32_t y = 0;
	int32_t w = 0;
	int32_t h = 0;
	if (call_int(call, "x", &x) && call_int(call, "y", &y) && call_int(call, "width", &w) &&
	    call_int(call, "height", &h))
	{
		centred_bounds(out, x, y, w, h);
		return true;
	}
	*why = linear ? "provide x1/y1/x2/y2 or left/top/right/bottom for a line or arrow"
	              : "provide x/y/width/height or left/top/right/bottom for a shape";
	return false;
}

static void apply_style_json(const txt_json* doc, txt_json_node obj, fd_style* style)
{
	dd_string s;
	int32_t n = 0;
	bool b = false;
	if (json_string(doc, obj, "fill", &s))
	{
		apply_colour_field(s, &style->has_fill, &style->fill);
	}
	if (json_string(doc, obj, "fill_end", &s))
	{
		apply_colour_field(s, &style->gradient, &style->fill_end);
	}
	if (json_string(doc, obj, "gradient_direction", &s))
	{
		style->direction = fd_string_equal_nocase(s, cstr("right")) ? FD_GRADIENT_RIGHT : FD_GRADIENT_DOWN;
	}
	if (json_string(doc, obj, "line", &s))
	{
		apply_colour_field(s, &style->has_line, &style->line);
	}
	if (json_number(doc, obj, "line_width", &n))
	{
		style->line_width = clamp_i32(n, 1, FD_LINE_WIDTH_MAX);
	}
	if (json_flag(doc, obj, "start_arrow", &b))
	{
		style->start_arrow = b;
	}
	if (json_flag(doc, obj, "end_arrow", &b))
	{
		style->end_arrow = b;
	}
	if (json_string(doc, obj, "text_colour", &s))
	{
		style->text_colour = fd_colour_from_hex(s, style->text_colour);
	}
	if (json_number(doc, obj, "font_size", &n))
	{
		style->font_size = clamp_i32(n, 6, 72);
	}
}

static void apply_style_call(const ui_agent_call* call, fd_style* style)
{
	dd_string s;
	int32_t n = 0;
	if (ui_agent_arg_has(call, cstr("fill")))
	{
		s = ui_agent_arg_text(call, cstr("fill"), none());
		if (s.len != 0)
		{
			apply_colour_field(s, &style->has_fill, &style->fill);
		}
	}
	if (ui_agent_arg_has(call, cstr("fill_end")))
	{
		s = ui_agent_arg_text(call, cstr("fill_end"), none());
		if (s.len != 0)
		{
			apply_colour_field(s, &style->gradient, &style->fill_end);
		}
	}
	if (ui_agent_arg_has(call, cstr("gradient_direction")))
	{
		s = ui_agent_arg_text(call, cstr("gradient_direction"), none());
		if (s.len != 0)
		{
			style->direction = fd_string_equal_nocase(s, cstr("right")) ? FD_GRADIENT_RIGHT : FD_GRADIENT_DOWN;
		}
	}
	if (ui_agent_arg_has(call, cstr("line")))
	{
		s = ui_agent_arg_text(call, cstr("line"), none());
		if (s.len != 0)
		{
			apply_colour_field(s, &style->has_line, &style->line);
		}
	}
	if (call_int(call, "line_width", &n))
	{
		style->line_width = clamp_i32(n, 1, FD_LINE_WIDTH_MAX);
	}
	if (ui_agent_arg_has(call, cstr("start_arrow")))
	{
		style->start_arrow = ui_agent_arg_flag(call, cstr("start_arrow"), style->start_arrow);
	}
	if (ui_agent_arg_has(call, cstr("end_arrow")))
	{
		style->end_arrow = ui_agent_arg_flag(call, cstr("end_arrow"), style->end_arrow);
	}
	if (ui_agent_arg_has(call, cstr("text_colour")))
	{
		s = ui_agent_arg_text(call, cstr("text_colour"), none());
		if (s.len != 0)
		{
			style->text_colour = fd_colour_from_hex(s, style->text_colour);
		}
	}
	if (call_int(call, "font_size", &n))
	{
		style->font_size = clamp_i32(n, 6, 72);
	}
}

static dd_string doc_title(const fd_document* d, uint8_t storage[TITLE_BUF])
{
	ld_string_buf buf = ld_string_buf_make(dd_slice_u8_make(storage, TITLE_BUF));
	fd_document_title(d, &buf);
	return ld_string_buf_text(&buf);
}

/* ---- What the window shows ---------------------------------------------------------------------------------------- */

void fda_agent_view(fda_app* a, txt_json_writer* json, ld_string_buf* text, size_t listed)
{
	txt_json_writer_member_integer(json, cstr("tabs"), (int64_t)a->count);
	txt_json_writer_member_boolean(json, cstr("sidebar"), a->sidebar_shown);
	const fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		ld_string_buf_add(text, cstr("No drawing is open"));
		return;
	}
	const fd_document* doc = view->doc;
	uint8_t title_buf[TITLE_BUF];
	const dd_string title = doc_title(doc, title_buf);
	txt_json_writer_member_text(json, cstr("drawing"), title);
	if (doc->path_len != 0)
	{
		txt_json_writer_member_text(json, cstr("path"), fd_document_path(doc));
	}
	txt_json_writer_member_boolean(json, cstr("modified"), fd_document_modified(doc));
	txt_json_writer_member_integer(json, cstr("shape_count"), (int64_t)doc->count);
	txt_json_writer_member_integer(json, cstr("selected"), (int64_t)view->selection_count);

	char line[LINE_BUF];
	(void)snprintf(line, sizeof line,
	               "%.*s%s, tab %" PRId32 " of %" PRIu32 ": %" PRIu32 " shapes, %" PRIu32 " selected",
	               width_of(title.len), chars_of(title), fd_document_modified(doc) ? " (modified)" : "", a->active + 1,
	               a->count, doc->count, view->selection_count);
	ld_string_buf_add(text, cstr(line));

	txt_json_writer_key(json, cstr("shapes"));
	txt_json_writer_array(json);
	for (uint32_t i = 0; i < doc->count && (size_t)i < listed; ++i)
	{
		const fd_object* o = &doc->objects[i];
		const dd_string kind = fd_shape_name(o->kind);
		const dd_string label = fd_object_text(o);
		txt_json_writer_object(json);
		txt_json_writer_member_text(json, cstr("shape"), kind);
		if (label.len != 0)
		{
			txt_json_writer_member_text(json, cstr("text"), label);
		}
		txt_json_writer_end_object(json);
		(void)snprintf(line, sizeof line, "\n  %.*s%s%.*s%s", width_of(kind.len), chars_of(kind),
		               label.len != 0 ? " \"" : "", width_of(label.len), chars_of(label), label.len != 0 ? "\"" : "");
		ld_string_buf_add(text, cstr(line));
	}
	txt_json_writer_end_array(json);
}

/* ---- open --------------------------------------------------------------------------------------------------------- */

static void run_open(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	const dd_string path = ui_agent_arg_text(call, cstr("path"), none());
	(void)ctx;
	if (path.len == 0)
	{
		fail(call, "Say which drawing to open: its full path");
		return;
	}
	if (refused_busy(a, call))
	{
		return;
	}
	const ui_agent_job_id job = start_job(call);
	if (job == 0)
	{
		return;
	}
	ui_agent* agent = ui_agent_call_agent(call);
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_open_path(a, path, agent, job, &error) != DD_OK)
	{
		char message[LINE_BUF + FD_PATH_TEXT];
		(void)snprintf(message, sizeof message, "Could not open %.*s: %s", width_of(path.len), chars_of(path),
		               error.text);
		end_job(agent, job, message);
	}
	ui_agent_call_wait(call, job, false);
}

/* ---- drawing_new -------------------------------------------------------------------------------------------------- */

static void run_drawing_new(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	if (refused_busy(a, call))
	{
		return;
	}
	fd_view* view = fda_new_document(a);
	if (view == NULL)
	{
		fail(call, "Could not create a new drawing.");
		return;
	}
	fd_document* doc = view->doc;
	if (ui_agent_arg_has(call, cstr("width")) || ui_agent_arg_has(call, cstr("height")))
	{
		ld_size page = doc->page;
		(void)call_int(call, "width", &page.width);
		(void)call_int(call, "height", &page.height);
		fd_document_set_page(doc, page);
	}
	const dd_string paper = ui_agent_arg_text(call, cstr("paper_colour"), none());
	if (paper.len != 0)
	{
		fd_document_set_paper(doc, fd_colour_from_hex(paper, doc->paper));
	}
	/* The page and paper asked for are where the drawing starts, not edits to it. */
	fd_document_mark_saved(doc, doc->state);
	fda_refresh(a);
	ui_agent_result* r = ui_agent_call_result(call);
	txt_json_writer* json = ui_agent_result_json(r);
	txt_json_writer_object(json);
	fda_agent_view(a, json, &r->text, 20);
	txt_json_writer_end_object(json);
}

/* ---- drawing_save ------------------------------------------------------------------------------------------------- */

static void run_drawing_save(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	if (refused_busy(a, call))
	{
		return;
	}
	fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		fail(call, "No drawing is open.");
		return;
	}
	fd_view_end_editing(view);
	const dd_string given = ui_agent_arg_text(call, cstr("path"), none());
	const dd_string target = given.len != 0 ? given : fd_document_path(view->doc);
	if (target.len == 0)
	{
		fail(call, "Drawing is untitled: pass path to save to.");
		return;
	}
	const ui_agent_job_id job = start_job(call);
	if (job == 0)
	{
		return;
	}
	ui_agent* agent = ui_agent_call_agent(call);
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_save_path(a, a->active, target, agent, job, &error) != DD_OK)
	{
		char message[LINE_BUF + FD_PATH_TEXT];
		(void)snprintf(message, sizeof message, "Could not save %.*s: %s", width_of(target.len), chars_of(target),
		               error.text);
		end_job(agent, job, message);
	}
	ui_agent_call_wait(call, job, false);
}

/* ---- drawing_export ----------------------------------------------------------------------------------------------- */

static void run_drawing_export(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	if (refused_busy(a, call))
	{
		return;
	}
	fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		fail(call, "No drawing is open.");
		return;
	}
	fd_view_end_editing(view);
	const dd_string target = ui_agent_arg_text(call, cstr("path"), none());
	const ui_agent_job_id job = start_job(call);
	if (job == 0)
	{
		return;
	}
	ui_agent* agent = ui_agent_call_agent(call);
	dd_error error;
	memset(&error, 0, sizeof error);
	if (fda_export_path(a, a->active, target, agent, job, &error) != DD_OK)
	{
		char message[LINE_BUF + FD_PATH_TEXT];
		(void)snprintf(message, sizeof message, "Could not export PNG to %.*s%s%s", width_of(target.len),
		               chars_of(target), error.text[0] != 0 ? ": " : "", error.text);
		end_job(agent, job, message);
	}
	ui_agent_call_wait(call, job, false);
}

/* ---- A file's read or write, done --------------------------------------------------------------------------------- */

void fda_agent_job_done(fda_app* a, const fda_job* job)
{
	if (job->agent == NULL || job->agent_job == 0)
	{
		return;
	}
	const dd_string path = dd_string_make(job->path, job->path_len);
	ui_agent_result r;
	ui_agent_result_init(&r, dd_slice_u8_make(a->answer_text, sizeof a->answer_text),
	                     dd_slice_u8_make(a->answer_json, sizeof a->answer_json));
	char line[LINE_BUF + FD_PATH_TEXT];
	if (job->status != DD_OK)
	{
		if (job->kind == FDA_JOB_EXPORT)
		{
			(void)snprintf(line, sizeof line, "Could not export PNG to %.*s%s%s", width_of(path.len), chars_of(path),
			               job->error.text[0] != 0 ? ": " : "", job->error.text);
		}
		else
		{
			(void)snprintf(line, sizeof line, "Could not %s %.*s: %s", job->kind == FDA_JOB_OPEN ? "open" : "save",
			               width_of(path.len), chars_of(path), job->error.text);
		}
		ui_agent_result_fail(&r, cstr(line));
	}
	else if (job->kind == FDA_JOB_OPEN)
	{
		txt_json_writer* json = ui_agent_result_json(&r);
		txt_json_writer_object(json);
		fda_agent_view(a, json, &r.text, 20);
		txt_json_writer_end_object(json);
	}
	else
	{
		(void)snprintf(line, sizeof line, "%s %.*s", job->kind == FDA_JOB_SAVE ? "Saved" : "Exported",
		               width_of(path.len), chars_of(path));
		ui_agent_result_say(&r, cstr(line));
		txt_json_writer* json = ui_agent_result_json(&r);
		txt_json_writer_object(json);
		txt_json_writer_member_text(json, cstr("path"), path);
		txt_json_writer_member_integer(json, cstr("shape_count"), job->doc != NULL ? (int64_t)job->doc->count : 0);
		txt_json_writer_end_object(json);
	}
	ui_agent_job_complete(job->agent, job->agent_job, &r);
}

/* ---- drawing_inspect ---------------------------------------------------------------------------------------------- */

static void write_hex_member(txt_json_writer* json, const char* key, fd_colour colour)
{
	char hex[8];
	fd_colour_to_hex(colour, hex);
	txt_json_writer_member_text(json, cstr(key), cstr(hex));
}

static void run_drawing_inspect(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	const fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		fail(call, "No drawing is open.");
		return;
	}
	const fd_document* doc = view->doc;
	uint8_t title_buf[TITLE_BUF];
	const dd_string title = doc_title(doc, title_buf);

	ui_agent_result* r = ui_agent_call_result(call);
	txt_json_writer* json = ui_agent_result_json(r);
	txt_json_writer_object(json);
	txt_json_writer_member_text(json, cstr("title"), title);
	txt_json_writer_member_boolean(json, cstr("modified"), fd_document_modified(doc));
	txt_json_writer_member_integer(json, cstr("page_width"), doc->page.width);
	txt_json_writer_member_integer(json, cstr("page_height"), doc->page.height);
	write_hex_member(json, "paper_colour", doc->paper);
	txt_json_writer_member_integer(json, cstr("shape_count"), (int64_t)doc->count);
	if (doc->path_len != 0)
	{
		txt_json_writer_member_text(json, cstr("path"), fd_document_path(doc));
	}

	char line[LINE_BUF];
	(void)snprintf(line, sizeof line, "%.*s (%" PRId32 "x%" PRId32 ", %" PRIu32 " shapes):", width_of(title.len),
	               chars_of(title), doc->page.width, doc->page.height, doc->count);
	ui_agent_result_say(r, cstr(line));

	txt_json_writer_key(json, cstr("shapes"));
	txt_json_writer_array(json);
	for (uint32_t i = 0; i < doc->count; ++i)
	{
		const fd_object* o = &doc->objects[i];
		const dd_string kind = fd_shape_name(o->kind);
		const dd_string label = fd_object_text(o);
		txt_json_writer_object(json);
		txt_json_writer_member_integer(json, cstr("id"), (int64_t)o->id);
		txt_json_writer_member_text(json, cstr("shape"), kind);
		txt_json_writer_member_integer(json, cstr("left"), o->position.left);
		txt_json_writer_member_integer(json, cstr("top"), o->position.top);
		txt_json_writer_member_integer(json, cstr("right"), o->position.right);
		txt_json_writer_member_integer(json, cstr("bottom"), o->position.bottom);
		txt_json_writer_member_text(json, cstr("text"), label);
		txt_json_writer_member_boolean(json, cstr("selected"), fd_view_is_selected(view, o->id));
		txt_json_writer_key(json, cstr("style"));
		txt_json_writer_object(json);
		txt_json_writer_member_boolean(json, cstr("has_fill"), o->style.has_fill);
		write_hex_member(json, "fill", o->style.fill);
		txt_json_writer_member_boolean(json, cstr("gradient"), o->style.gradient);
		write_hex_member(json, "fill_end", o->style.fill_end);
		txt_json_writer_member_text(json, cstr("gradient_direction"),
		                            cstr(o->style.direction == FD_GRADIENT_RIGHT ? "right" : "down"));
		txt_json_writer_member_boolean(json, cstr("has_line"), o->style.has_line);
		write_hex_member(json, "line", o->style.line);
		txt_json_writer_member_integer(json, cstr("line_width"), o->style.line_width);
		txt_json_writer_member_boolean(json, cstr("start_arrow"), o->style.start_arrow);
		txt_json_writer_member_boolean(json, cstr("end_arrow"), o->style.end_arrow);
		write_hex_member(json, "text_colour", o->style.text_colour);
		txt_json_writer_member_integer(json, cstr("font_size"), o->style.font_size);
		txt_json_writer_end_object(json);
		txt_json_writer_end_object(json);

		(void)snprintf(line, sizeof line,
		               "\n  #%" PRIu64 " %.*s [%" PRId32 ",%" PRId32 ",%" PRId32 ",%" PRId32 "]%s%.*s%s", o->id,
		               width_of(kind.len), chars_of(kind), o->position.left, o->position.top, o->position.right,
		               o->position.bottom, label.len != 0 ? " \"" : "", width_of(label.len), chars_of(label),
		               label.len != 0 ? "\"" : "");
		ui_agent_result_say(r, cstr(line));
	}
	txt_json_writer_end_array(json);
	txt_json_writer_end_object(json);
}

/* ---- shape_add ---------------------------------------------------------------------------------------------------- */

static bool build_shape_from_json(const txt_json* doc, txt_json_node spec, size_t index, const fd_style* defaults,
                                  fd_object* out, char* why, size_t why_size)
{
	dd_string kind_name = none();
	if (!json_string(doc, spec, "shape", &kind_name))
	{
		(void)snprintf(why, why_size, "shapes[%zu] is missing 'shape'.", index);
		return false;
	}
	fd_shape kind = FD_SHAPE_RECTANGLE;
	if (!fd_shape_from_name_nocase(kind_name, &kind))
	{
		(void)snprintf(why, why_size, "Unknown shape '%.*s'; call help topic shapes for valid kinds.",
		               width_of(kind_name.len), chars_of(kind_name));
		return false;
	}
	ld_rect bounds = {0, 0, 0, 0};
	const char* reason = "";
	if (!read_bounds_json(doc, spec, fd_shape_linear(kind), &bounds, &reason))
	{
		(void)snprintf(why, why_size, "shapes[%zu] (%.*s): %s", index, width_of(kind_name.len), chars_of(kind_name),
		               reason);
		return false;
	}
	hold_within_limit(&bounds);
	fd_style st = *defaults;
	if (kind == FD_SHAPE_ARROW)
	{
		st.end_arrow = true;
	}
	else if (kind == FD_SHAPE_LINE)
	{
		st.start_arrow = false;
		st.end_arrow = false;
	}
	apply_style_json(doc, spec, &st);
	*out = fd_object_make(kind, bounds, st);
	dd_string label = none();
	if (json_string(doc, spec, "text", &label))
	{
		fd_object_set_text(out, label);
	}
	return true;
}

static bool build_shape_from_call(const ui_agent_call* call, const fd_style* defaults, fd_object* out, char* why,
                                  size_t why_size)
{
	const dd_string kind_name = ui_agent_arg_text(call, cstr("shape"), none());
	if (kind_name.len == 0)
	{
		(void)snprintf(why, why_size, "shapes[0] is missing 'shape'.");
		return false;
	}
	fd_shape kind = FD_SHAPE_RECTANGLE;
	if (!fd_shape_from_name_nocase(kind_name, &kind))
	{
		(void)snprintf(why, why_size, "Unknown shape '%.*s'; call help topic shapes for valid kinds.",
		               width_of(kind_name.len), chars_of(kind_name));
		return false;
	}
	ld_rect bounds = {0, 0, 0, 0};
	const char* reason = "";
	if (!read_bounds_call(call, fd_shape_linear(kind), &bounds, &reason))
	{
		(void)snprintf(why, why_size, "shapes[0] (%.*s): %s", width_of(kind_name.len), chars_of(kind_name), reason);
		return false;
	}
	hold_within_limit(&bounds);
	fd_style st = *defaults;
	if (kind == FD_SHAPE_ARROW)
	{
		st.end_arrow = true;
	}
	else if (kind == FD_SHAPE_LINE)
	{
		st.start_arrow = false;
		st.end_arrow = false;
	}
	apply_style_call(call, &st);
	*out = fd_object_make(kind, bounds, st);
	if (ui_agent_arg_has(call, cstr("text")))
	{
		fd_object_set_text(out, ui_agent_arg_text(call, cstr("text"), none()));
	}
	return true;
}

static void run_shape_add(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	if (refused_busy(a, call))
	{
		return;
	}
	fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		fail(call, "No drawing is open.");
		return;
	}
	const fd_style defaults = fd_view_effective_style(view);
	fd_object* built = NULL;
	size_t count = 0;
	char why[LINE_BUF];
	why[0] = 0;

	const dd_string shapes_json = ui_agent_arg_json(call, cstr("shapes"));
	if (shapes_json.len != 0)
	{
		fd_json_doc parsed;
		dd_error error;
		memset(&parsed, 0, sizeof parsed);
		memset(&error, 0, sizeof error);
		if (fd_json_parse(shapes_json, a->alloc, &parsed, &error) != DD_OK)
		{
			fail(call, error.text[0] != 0 ? error.text : "Could not parse shapes.");
			return;
		}
		const txt_json_node root = txt_json_root(parsed.doc);
		if (txt_json_kind_of(parsed.doc, root) != TXT_JSON_ARRAY)
		{
			fd_json_free(&parsed);
			fail(call, "Pass a shapes array or a single shape specification.");
			return;
		}
		count = txt_json_element_count(parsed.doc, root);
		if (count == 0 || count > (size_t)MAX_SHAPES_BATCH)
		{
			fd_json_free(&parsed);
			fail(call, "Pass between 1 and 200 shapes.");
			return;
		}
		built = (fd_object*)dd_alloc(a->alloc, count * sizeof(fd_object));
		if (built == NULL)
		{
			fd_json_free(&parsed);
			fail(call, "Out of memory.");
			return;
		}
		bool ok = true;
		for (size_t i = 0; i < count; ++i)
		{
			const txt_json_node item = txt_json_element(parsed.doc, root, i);
			if (txt_json_kind_of(parsed.doc, item) != TXT_JSON_OBJECT)
			{
				(void)snprintf(why, sizeof why, "shapes[%zu] is not an object.", i);
				ok = false;
				break;
			}
			if (!build_shape_from_json(parsed.doc, item, i, &defaults, &built[i], why, sizeof why))
			{
				ok = false;
				break;
			}
		}
		fd_json_free(&parsed);
		if (!ok)
		{
			dd_free(a->alloc, built, count * sizeof(fd_object));
			fail(call, why);
			return;
		}
	}
	else if (ui_agent_arg_has(call, cstr("shape")))
	{
		count = 1;
		built = (fd_object*)dd_alloc(a->alloc, sizeof(fd_object));
		if (built == NULL)
		{
			fail(call, "Out of memory.");
			return;
		}
		if (!build_shape_from_call(call, &defaults, &built[0], why, sizeof why))
		{
			dd_free(a->alloc, built, sizeof(fd_object));
			fail(call, why);
			return;
		}
	}
	else
	{
		fail(call, "Pass a shapes array or a single shape specification.");
		return;
	}

	fd_view_end_editing(view);
	fd_document* doc = view->doc;
	uint64_t first = 0;
	const bool added = fd_document_add_all(doc, built, (uint32_t)count, &first);
	dd_free(a->alloc, built, count * sizeof(fd_object));
	if (!added)
	{
		fail(call, "Out of memory: no shape was added.");
		return;
	}
	ui_agent_result* r = ui_agent_call_result(call);
	txt_json_writer* json = ui_agent_result_json(r);
	txt_json_writer_object(json);
	txt_json_writer_key(json, cstr("ids"));
	txt_json_writer_array(json);
	for (size_t i = 0; i < count; ++i)
	{
		txt_json_writer_integer(json, (int64_t)(first + i));
	}
	txt_json_writer_end_array(json);
	txt_json_writer_member_integer(json, cstr("shape_count"), (int64_t)doc->count);
	txt_json_writer_end_object(json);

	fda_refresh(a);
	char text[LINE_BUF];
	(void)snprintf(text, sizeof text, "Added %zu shape%s (%" PRIu32 " total).", count, count == 1 ? "" : "s",
	               doc->count);
	ui_agent_result_say(r, cstr(text));
}

/* ---- shape_update ------------------------------------------------------------------------------------------------- */

static void run_shape_update(void* ctx, ui_agent_call* call)
{
	fda_app* a = fda_app_get();
	(void)ctx;
	if (refused_busy(a, call))
	{
		return;
	}
	fd_view* view = fda_active_view(a);
	if (view == NULL)
	{
		fail(call, "No drawing is open.");
		return;
	}
	fd_view_end_editing(view);

	double id_number = 0.0;
	if (!ui_agent_arg_number(call, cstr("id"), &id_number) || id_number < 1.0)
	{
		fail(call, "Provide a valid shape id.");
		return;
	}
	const uint64_t id = (uint64_t)id_number;
	fd_document* doc = view->doc;
	if (!fd_document_contains(doc, id))
	{
		char message[LINE_BUF];
		(void)snprintf(message, sizeof message, "No shape with id %" PRIu64 ": call drawing_inspect to list ids.", id);
		fail(call, message);
		return;
	}

	if (ui_agent_arg_flag(call, cstr("delete"), false))
	{
		fd_document_begin_change(doc);
		fd_document_remove(doc, id);
		fd_document_commit_change(doc);
		fd_view_drop_missing_selection(view);
		fda_refresh(a);

		ui_agent_result* r = ui_agent_call_result(call);
		char text[LINE_BUF];
		(void)snprintf(text, sizeof text, "Deleted shape #%" PRIu64 " (%" PRIu32 " remaining).", id, doc->count);
		ui_agent_result_say(r, cstr(text));
		txt_json_writer* json = ui_agent_result_json(r);
		txt_json_writer_object(json);
		txt_json_writer_member_integer(json, cstr("id"), (int64_t)id);
		txt_json_writer_member_boolean(json, cstr("deleted"), true);
		txt_json_writer_member_integer(json, cstr("shape_count"), (int64_t)doc->count);
		txt_json_writer_end_object(json);
		return;
	}

	/* Every argument is read into a copy before the change opens, so one refused leaves the shape as it was. */
	fd_object edited = *fd_document_find(doc, id);
	const dd_string kind_name = ui_agent_arg_text(call, cstr("shape"), none());
	if (kind_name.len != 0 && !fd_shape_from_name_nocase(kind_name, &edited.kind))
	{
		char message[LINE_BUF];
		(void)snprintf(message, sizeof message, "Unknown shape '%.*s'.", width_of(kind_name.len), chars_of(kind_name));
		fail(call, message);
		return;
	}
	if (ui_agent_arg_has(call, cstr("dx")) || ui_agent_arg_has(call, cstr("dy")))
	{
		int32_t dx = 0;
		int32_t dy = 0;
		(void)call_int(call, "dx", &dx);
		(void)call_int(call, "dy", &dy);
		/* Held to the limit first, so the offset cannot overflow. */
		fd_object_offset(&edited, clamp_i32(dx, -FD_MAX_COORDINATE, FD_MAX_COORDINATE),
		                 clamp_i32(dy, -FD_MAX_COORDINATE, FD_MAX_COORDINATE));
	}
	if (ui_agent_arg_has(call, cstr("left")) || ui_agent_arg_has(call, cstr("x1")) || ui_agent_arg_has(call, cstr("x")))
	{
		const char* why = "";
		if (!read_bounds_call(call, fd_shape_linear(edited.kind), &edited.position, &why))
		{
			fail(call, why);
			return;
		}
	}
	hold_within_limit(&edited.position);
	if (ui_agent_arg_has(call, cstr("text")))
	{
		fd_object_set_text(&edited, ui_agent_arg_text(call, cstr("text"), none()));
	}
	apply_style_call(call, &edited.style);

	fd_document_begin_change(doc);
	*fd_document_find(doc, id) = edited;
	const dd_string z = ui_agent_arg_text(call, cstr("z_order"), none());
	if (z.len != 0)
	{
		if (dd_string_eq(z, cstr("front")))
		{
			fd_document_move_to_front(doc, id);
		}
		else if (dd_string_eq(z, cstr("back")))
		{
			fd_document_move_to_back(doc, id);
		}
		else if (dd_string_eq(z, cstr("forward")))
		{
			fd_document_move_forward(doc, id);
		}
		else if (dd_string_eq(z, cstr("backward")))
		{
			fd_document_move_backward(doc, id);
		}
	}
	fd_document_commit_change(doc);
	fda_refresh(a);

	ui_agent_result* r = ui_agent_call_result(call);
	char text[LINE_BUF];
	(void)snprintf(text, sizeof text, "Updated shape #%" PRIu64 ".", id);
	ui_agent_result_say(r, cstr(text));
	txt_json_writer* json = ui_agent_result_json(r);
	txt_json_writer_object(json);
	txt_json_writer_member_integer(json, cstr("id"), (int64_t)id);
	txt_json_writer_member_boolean(json, cstr("modified"), fd_document_modified(doc));
	txt_json_writer_member_integer(json, cstr("shape_count"), (int64_t)doc->count);
	txt_json_writer_end_object(json);
}

/* ---- The hooks ---------------------------------------------------------------------------------------------------- */

static void status_heard(void* ctx, ui_agent_out* out)
{
	(void)ctx;
	ld_string_buf_add(out->text, cstr("; "));
	fda_agent_view(fda_app_get(), out->json, out->text, 0);
}

static void view_heard(void* ctx, ui_agent_out* out, size_t listed)
{
	(void)ctx;
	fda_agent_view(fda_app_get(), out->json, out->text, listed);
}

static void busy_heard(void* ctx, ui_agent_list* out)
{
	const fda_app* a = fda_app_get();
	(void)ctx;
	fda_jobs_busy(&fda_app_get()->jobs, out);
	if (a->file_dialog_open) ui_agent_list_add(out, cstr("a file dialog is open"));
}

static void facts_heard(void* ctx, ui_agent_list* out)
{
	const fda_app* a = fda_app_get();
	(void)ctx;
	ui_agent_list_add(out, cstr("sidebar"));
	ui_agent_list_add(out, cstr(a->sidebar_shown ? "shown" : "hidden"));
	ui_agent_list_add(out, cstr("printing"));
	ui_agent_list_add(out, cstr(fd_print_available() ? "available" : "unavailable"));
	ui_agent_list_add(out, cstr("window"));
	ui_agent_list_add(out, cstr(a->offscreen ? "out of sight" : "on the desktop"));
}

static void counter(ui_agent_out* out, const char* name, uint64_t value)
{
	txt_json_writer_member_integer(out->json, cstr(name), value <= (uint64_t)INT64_MAX ? (int64_t)value : INT64_MAX);
	ld_string_buf_add(out->text, cstr(name));
	ld_string_buf_add(out->text, cstr(": "));
	ld_string_buf_add_u64(out->text, value);
	ld_string_buf_add(out->text, cstr("\n"));
}

static void counters_heard(void* ctx, ui_agent_out* out)
{
	fda_app* a = fda_app_get();
	const fd_view* view = fda_active_view(a);
	const fda_heap_usage heap = fda_heap_usage_now();
	(void)ctx;
	counter(out, "tabs", (uint64_t)a->count);
	counter(out, "shapes", view != NULL ? (uint64_t)view->doc->count : 0u);
	counter(out, "selected", view != NULL ? (uint64_t)view->selection_count : 0u);
	counter(out, "heap_live_bytes", heap.live_bytes);
	counter(out, "heap_live_blocks", heap.live_blocks);
	counter(out, "heap_peak_bytes", heap.peak_bytes);
	counter(out, "heap_refused", heap.refused);
}

/* ---- The tables --------------------------------------------------------------------------------------------------- */

static const ui_agent_tool fda_tools[] = {
	{.name = DD_STR("open"),
     .title = DD_STR("Open a drawing"),
     .description = {(const uint8_t*)open_description, sizeof open_description - 1},
     .input_schema = {(const uint8_t*)open_schema, sizeof open_schema - 1},
     .tier = UI_AGENT_TIER_READ,
     .flags = UI_AGENT_TOOL_READ_ONLY | UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_open},
	{.name = DD_STR("drawing_new"),
     .title = DD_STR("Create a new drawing tab"),
     .description = {(const uint8_t*)drawing_new_description, sizeof drawing_new_description - 1},
     .input_schema = {(const uint8_t*)drawing_new_schema, sizeof drawing_new_schema - 1},
     .tier = UI_AGENT_TIER_READ,
     .flags = UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_drawing_new},
	{.name = DD_STR("drawing_save"),
     .title = DD_STR("Save the active drawing"),
     .description = {(const uint8_t*)drawing_save_description, sizeof drawing_save_description - 1},
     .input_schema = {(const uint8_t*)drawing_save_schema, sizeof drawing_save_schema - 1},
     .tier = UI_AGENT_TIER_WRITE,
     .flags = UI_AGENT_TOOL_DESTRUCTIVE | UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_drawing_save},
	{.name = DD_STR("drawing_export"),
     .title = DD_STR("Export the active drawing as PNG"),
     .description = {(const uint8_t*)drawing_export_description, sizeof drawing_export_description - 1},
     .input_schema = {(const uint8_t*)drawing_export_schema, sizeof drawing_export_schema - 1},
     .tier = UI_AGENT_TIER_WRITE,
     .flags = UI_AGENT_TOOL_DESTRUCTIVE | UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_drawing_export},
	{.name = DD_STR("drawing_inspect"),
     .title = DD_STR("Inspect all shapes and page properties"),
     .description = {(const uint8_t*)drawing_inspect_description, sizeof drawing_inspect_description - 1},
     .input_schema = {(const uint8_t*)drawing_inspect_schema, sizeof drawing_inspect_schema - 1},
     .tier = UI_AGENT_TIER_READ,
     .flags = UI_AGENT_TOOL_READ_ONLY | UI_AGENT_TOOL_IDEMPOTENT | UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_drawing_inspect},
	{.name = DD_STR("shape_add"),
     .title = DD_STR("Add shapes or arrows to the drawing"),
     .description = {(const uint8_t*)shape_add_description, sizeof shape_add_description - 1},
     .input_schema = {(const uint8_t*)shape_add_schema, sizeof shape_add_schema - 1},
     .tier = UI_AGENT_TIER_WRITE,
     .flags = UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_shape_add},
	{.name = DD_STR("shape_update"),
     .title = DD_STR("Modify or delete a shape"),
     .description = {(const uint8_t*)shape_update_description, sizeof shape_update_description - 1},
     .input_schema = {(const uint8_t*)shape_update_schema, sizeof shape_update_schema - 1},
     .tier = UI_AGENT_TIER_WRITE,
     .flags = UI_AGENT_TOOL_DESTRUCTIVE | UI_AGENT_TOOL_NEEDS_WINDOW,
     .run = run_shape_update},
};

static const ui_agent_topic fda_topics[] = {
	{.name = DD_STR("overview"), .text = {(const uint8_t*)overview_topic, sizeof overview_topic - 1}},
	{.name = DD_STR("shapes"), .text = {(const uint8_t*)shapes_topic, sizeof shapes_topic - 1}},
};

static const ui_agent_app fda_agent = {
	.name = DD_STR("fast-draw"),
	.version = DD_STR(FD_VERSION),
	.instructions = {(const uint8_t*)fda_instructions, sizeof fda_instructions - 1},
	.topics = fda_topics,
	.topic_count = sizeof fda_topics / sizeof fda_topics[0],
	.tools = fda_tools,
	.tool_count = sizeof fda_tools / sizeof fda_tools[0],
	.busy = busy_heard,
	.status = status_heard,
	.view = view_heard,
	.facts = facts_heard,
	.counters = counters_heard,
};

const ui_agent_app* fda_agent_tables(void)
{
	return &fda_agent;
}
