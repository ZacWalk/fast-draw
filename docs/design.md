# fast-draw design

fast-draw is one window on libdesktop's [views](../../libdesktop/docs/ui.md) and
[platform](../../libdesktop/docs/platform.md), in four slots (`fda_slots`): the menu, hidden where the system shows a
global menu; the sidebar of tools and styles; the tabs; and the canvas. The model, `fd.h`, knows no window, and
`fd_app.h` binds it to the views. It follows [the design in brief](../../dd/docs/apps.md#the-design-in-brief) and
[applications in C](../../dd/docs/c.md#applications-in-c). The agent's tools are in [mcp.md](mcp.md), and the rules
for changing fast-draw in [AGENTS.md](../AGENTS.md).

## The parts

Everything is in `src/`. `CMakeLists.txt` builds all but `main.c` into the static library `fast-draw-lib`, which the
tests link too, with `print_win.c` on Windows and `print_none.c` elsewhere.

| Part | What it does |
| --- | --- |
| `fd.h` | The model's header |
| `geometry.c` | Rectangles, the document-to-device transform, and the UTF-8 a label is edited in |
| `style.c` | The default style, the delta a sidebar control applies (`fd_style_apply_delta`), hex colours, JSON |
| `path.c` | Contours, flattened, and their hit tests; the 16 shapes' outlines and names; arrow heads |
| `object.c` | An object's outline, bounds, hit test, handles and label box, and objects as JSON |
| `json.c` | `fd_text`, the indenting writer, the parser (`fd_json_parse` skips a BOM), readers with fallbacks |
| `document.c` | The objects back to front, the paper and page, the undo history, and the `.fdr` file |
| `view.c` | One tab: its selection, tool, new shapes' style, drags, label editing, zoom, scroll and commands |
| `render.c` | Objects into draw's recorder for the canvas, and the page rastered alone for export and print |
| `png.c` | The page as a PNG, through libfiles' `lf_encode_png` |
| `print_win.c` | Windows' printer dialog (`PrintDlgW`) and GDI |
| `print_none.c` | `fd_print_available` is false, so `commands_changed` hides Print |
| `fd_app.h`, `app.c` | The window: its views, commands, tabs, dialogs, the clipboard and closing |
| `agent.c` | The agent's tools, instructions, help topics and counters (`fda_agent_tables`) |
| `heap.c` | The allocator: the C runtime's `malloc` and `free`, counted |
| `main.c` | Looks for `-test`, then runs the platform's loop (`pf_run`) with `fda_config` and `fda_callbacks` |

## Data

- **One block holds the window**: `static fda_app app` in `app.c`, reached through `fda_app_get`
  ([instances, one block](../../dd/docs/memory.md#instances-one-block)). It holds the views' blocks (menu, sidebar,
  tabs, canvas, and the message, prompt and paper dialogs); up to 32 tabs (`FDA_TABS`) as `views` and `keys`, with
  `count` and `active` (-1 for none); the close in progress; and the command states. `app_start` clears it but for
  `headless`, which `fda_config` sets before the loop.
- **A tab owns a view, and the view its document**: both come from `pf_allocator()`, kept as `alloc`, which is the
  allocator `main.c` gave the platform; `remove_tab` and `app_stop` destroy them. A document holds 128 undo and 128
  redo snapshots and a 1024-byte path inline, so it is large: make it with `fd_document_create`. A new one is Letter
  landscape (1100 by 850) on white paper, and the window numbers untitled drawings from `next_untitled`.
- **Each tab has its own settings**: `fd_view` holds the selection (a growable array of ids, the primary first), the
  tool, the style new shapes take, zoom, scroll, grid and snap. A new view has the Select tool, the default style,
  zoom 1, the grid shown and snap on; `fd_view_create` given no document makes a blank one.
- **An object is a value**: `fd_object` holds its id, `kind`, `position`, `style` and its label inline (`text`, up to
  256 bytes, cut on a code point boundary), so objects copy by assignment and `fd_object_equal` compares them. The
  document's array runs back to front, and `fd_document_object_at` returns the frontmost hit.
- **Hold an id, never a pointer**: adding, removing, reordering, undo, redo, a cancelled change and a load each move
  or replace the array. An id is `++next_id`, never reused, and 0 is none: a refused add returns 0, which the
  selection ignores. Ids are not saved: a load numbers the objects afresh, and paste and duplicate make new ones.
- **Two coordinate spaces**: a document unit is 0.01 inch, with the origin at the page's centre and y up; a device
  unit is a canvas pixel, y down. `fd_view_transform` scales by `dpi_scale` × 0.96 × `zoom` (0.1 to 8, 1.25 a step)
  and puts the page's corner `FD_PAGE_MARGIN` dips from the canvas's, less the scroll; `fd_to_device` and `fd_to_doc`
  convert.
- **A position is two corners, in either order**: `fd_object_move_handle` moves a corner without reordering, so a
  resize can turn a shape over. Normalize before comparing sides (`fd_rect_normalized`), and mind that afterwards
  `top` is the lower y. A line or arrow keeps its start at left,top and its end at right,bottom, so normalizing its
  position in place would draw another line; it has 2 handles, a shape 8.
- **What is drawn is what is hit**: an outline is built in device pixels as flattened contours, at most 640 points
  (`FD_PATH_POINTS`) in 16 contours (`FD_PATH_CONTOURS`); what does not fit is left off, and `overflow` says so. A
  closed contour fills as a polygon and an open one is stroked a capsule a segment; a line or arrow is never filled.
  The hit test builds the same outline at scale 1.
- **A label needs a text cache**: it is laid out in sans-serif at its style's point size, centred on as many lines as
  it needs within `fd_label_rect` and clipped to it, and drawn only when the caller passes a text cache. The canvas
  passes the window's; `fd_render_document` makes its own from the text host it is given.
- **The model never calls the window**: a view records what it did in `dirty`, `changed` and `cursor`, and
  `after_view` reads them after each event: dirty or a new cursor asks for a paint, and `changed` runs `fda_refresh`,
  which brings the tabs, title, sidebar and command states up to date.
- **A tab's key** starts at `first_tab_key`, 2^32, above any tab's position, because the tab control names a tab by
  its key, or by its position where it has no key for it (`index_of_item`). Across a dialog the tab is found again by
  key: `dialog_key` for a file dialog, `paper_key` for the paper dialog, `closing_key` for the prompt. The paper dialog
  keeps its own key because an agent may show it while a person's file dialog is open.
- **The clipboard holds JSON**: Copy writes the selection as an array of objects (`fd_view_copy_text`). Paste reads
  such an array back (`fd_view_paste_text`) and adds each object 25 units right and down, selected, in one change.
  Paste is offered while the clipboard holds any text, and a headless run neither reads nor writes the clipboard.
  While a label is typed, Cut and Paste belong to the label, which has no clipboard of its own: Cut neither copies nor
  deletes, and `fd_view_paste_text` refuses, as a paste would join the label's open change.

## Threads

The UI owns the tabs and live drawings. Printing still runs there; `PrintDlgW` does not return until the printer
dialog closes. Other work crosses threads or arrives later:

- **File jobs** (`jobs.c`) run Open, Save and PNG export on one strand. Open owns a new document; Save and Export
  own a snapshot. The UI drains completed records and finds a saved tab by key, marking the saved snapshot's
  state rather than a newer edit. At shutdown the UI joins the strand, cancels waiting reads and finishes waiting
  writes before leaving.
- **A file dialog's answer** comes back to the canvas as a post (`UI_EV_POSTED`): `ask_for` gives
  `pf_file_dialog_show` the canvas's view, a token and the canvas's `generation`. `dialog_answered` drops a post whose
  generation is not the canvas's ([currency](../../dd/docs/threads.md#currency)); a dropped closing token
  (`TOKEN_WAIT_FOR_PROMPT`, `TOKEN_START_CLOSE_SAVE_AS` or `TOKEN_SAVE_CONTINUE`) ends the close it was to continue
  and keeps the drawing, as nothing else could end it. The generation marks a showing of the canvas, not a request:
  requests are told apart by token and `dialog_key`. `post_close_save_as` posts to the canvas the same way.
- **The allocator** `fda_heap` returns, which the libraries and the platform take their memory from, is called from
  the loop's thread, from sys's pool while a frame is drawn, and from the threads that post. Its counts are sys's
  atomics and it takes no lock; the peak rises by a compare-exchange loop. `fda_heap_usage_now` reads the counts for
  the agent's counters.

## Starting

- `main.c` looks for `-test` or `/test`, in any case (`is_test_switch`), before the loop, because a headless run is
  configured then: `fda_config` gives it no name, so its log stays in memory, and sets `app.headless`. It asks for
  software rendering by default (`PF_RENDER_SOFTWARE_DEFAULT`; see [rendering](../../dd/docs/apps.md#rendering)) and
  passes no arguments, so the platform reads the command line itself.
- `app_start` looks for `-test` again, opens the window offscreen when headless (`PF_WINDOW_OFFSCREEN`), and opens
  each drawing the command line names in a tab of its own, skipping agent switches and `-test`
  (`open_command_line`). A drawing that cannot be read is reported and leaves its blank tab; with none named, one
  blank drawing opens.

## Changes and undo

A change is the unit of undo. `fd_document_begin_change` counts its depth; the outermost begin copies the objects, the
paper, the page and the state (`change_before`). The outermost commit compares the document with that copy
(`snapshot_matches`), because drags, restyles and labels edit objects in place, and only there can it be told whether
anything changed:

- equal: the copy is freed and the state restored, so a click that moved nothing leaves no step;
- different: the copy goes on the undo stack, dropping the oldest beyond 128 (`FD_HISTORY`), redo is cleared, and the
  document takes a new state.

If the copy could not be made, the commit gives the document a new state and clears redo but adds no step, so an older
step is never taken for this edit, and a cancel cannot roll it back: what was done stays, under a new state.
`fd_document_cancel_change` closes every level at once and restores the copy, state included.

Every edit gives the document a state not used before (`changed`, counting `last_state` up), and a snapshot keeps the
state of the drawing it holds. The document is modified while its state is not the one saved (`fd_document_modified`,
`saved_state`): a load and a save mark the state saved, so undoing back to a saved drawing shows it unmodified, and
redoing away from it modified again. The page and paper the agent's `drawing_new` sets are marked saved too
(`fd_document_mark_saved`), as where the drawing starts.

Undo and redo swap whole arrays: the snapshot becomes the document's array, and the document's array, shrunk to its
count first (`shrink_to_count`), goes on the other stack, so a snapshot's size is always its count; if the memory for
the shrink is refused, so is the step, and nothing changes. Both are refused while a change is open (`step`), as a
drag owns the objects under it. The view offers Undo and Redo while a label is typed too: they end the label first,
committing it, then keep only the selected ids still in the document (`keep_existing_selection`).

A batch, whether the agent's `shape_add`, a paste or a duplicate, goes in through `fd_document_add_all` as one change,
the room for all of it taken first: it is added whole, or, when that memory is refused, not at all.

### Who holds a change open

- **A drag** (`begin_drag_change`, committed on release by `end_drag_change`). A press with a drawing tool adds a
  zero-size object and resizes it from a handle, 1 for a line or arrow and 4 for a shape; the Text tool's object is a
  rectangle with neither fill nor line. A press on a lone selection's handle resizes, Shift keeping a shape square. A
  press on an object selects it, Shift adding it or taking a selected one away, and moves what is selected; Ctrl
  duplicates the selection first, inside the same change, so a Ctrl-click leaves a step. A refused copy cancels at
  once and starts no drag.
- **Creating**: released under 8 units both ways, a new object takes the default 150 by 100, centred on the press.
  The tool returns to Select before the commit, and the Text tool then opens the label's change, so a text box and
  its words are two steps.
- **A label** (`text_change`): `fd_view_begin_editing` opens it with the caret at the end, on a double-click, or on
  F2 or Edit Text with one object selected. Enter, Tab and Escape all commit it; Escape does not revert. A label holds
  256 bytes, and what would pass that is not typed.
- **A band**, from a press on empty canvas, opens no change: it is kept in device pixels, and the release adds what
  lies wholly inside it to the selection (`fd_object_within`). The press clears the selection unless Shift is held.
- **Everything else is a change of its own**: a nudge (25 units, 1 with Shift), delete, duplicate, align (two or more
  selected), reorder (one), a page size, restyling the selection (only the fields the sidebar changed, which the
  view's style for new shapes takes too), a shape dropped from the sidebar, paste, `fd_view_set_label`, the paper
  dialog's OK, and the agent's `shape_add` (up to 200 shapes) and `shape_update`.

Moves and resizes snap to 25 units (`FD_MINOR_GRID`) unless snap is off or Alt is held. `fd_view_left_down` cancels
any drag first; with a label open, a press inside its object keeps typing and one elsewhere ends the label, so no drag
starts inside a label's change.

### What ends a drag or a label

A cancelled drag rolls back to the copy taken at the press, so a new object disappears and a moved one returns. A
label is never cancelled: ending it commits it.

- A command (`command_heard`), from the menu or a shortcut, cancels a drag before it runs. While a drag holds the
  pointer, Escape is the only key the canvas passes to the view.
- Losing the pointer's capture cancels the drag. The canvas losing the focus cancels the drag and ends the label.
- Activating another tab (`activate`), closing a tab (`close_tab`), each tab of a closing window (`continue_closing`)
  and the system's request to close (`UI_Q_CLOSE` on the canvas) cancel the drag and end the label.
- Save, Export and Print end the label (`save_tab`, `export_tab`, `print_tab`), as do choosing a drawing tool
  (`fd_view_set_tool`) and dropping a shape from the sidebar.
- The agent's `drawing_save`, `drawing_export`, `shape_add` and `shape_update` end the label. They, `open` and
  `drawing_new` are refused while a drag holds the pointer (`fda_agent_refusal`), as an edit would join the drag's
  change and a new tab would cancel it.
- Escape with no label open runs `FD_CMD_CANCEL`: it cancels the drag and returns to the Select tool.

## Tabs and closing

- **Opening**: `add_view` refuses a 33rd tab, destroying its view and saying so. A new tab takes the active tab's
  viewport and the next key, and becomes active. `fda_open_path` refuses (`DD_LIMIT`) before it reads anything when
  every tab is taken, and makes no tab for a drawing that cannot be read; its caller reports either.
- **The last tab**: closing it opens a blank drawing in its place (`remove_tab`).
- **Closing a tab** (`close_tab`) does nothing while another close is in progress. An unmodified tab goes at once;
  otherwise the close is `FDA_CLOSING_TAB`, the tab's key is kept in `closing_key`, and the prompt asks.
- **Closing the window** (`close_window`, from Exit or the system's request) is `FDA_CLOSING_WINDOW`:
  `continue_closing` activates the first modified tab not yet answered with Don't Save (`discarded_keys`) and asks
  about it, and when none is left it sets `closing_now` and closes the window. The canvas answers the system's request
  (`UI_Q_CLOSE`) yes when `closing_now` is set, the run is headless or an agent's, or nothing is modified; otherwise it
  starts `close_window` and answers no.
- **The prompt** (`ask_to_save`) is one block, `a->prompt`, cleared for each tab and shown modal: "Save changes to"
  the drawing's title, with Save, Don't Save and Cancel. A button records its answer and closes the prompt; the
  answer is acted on when the prompt has closed (`UI_EV_CLOSED`), since only then can the block serve the next tab.
  Closing it from its title bar is Cancel. Cancel, a failed save, or a prompt that cannot be shown ends the close
  (`end_closing`) and keeps every drawing.
- **Save for an untitled drawing** needs Save As, but the prompt's native window keeps the main window disabled until
  its pass ends. So `prompt_heard` posts `TOKEN_WAIT_FOR_PROMPT`, whose arrival posts `TOKEN_START_CLOSE_SAVE_AS`,
  which arrives after the prompt's window is gone and shows Save As; its answer saves and continues the close.

`ask_for` shows the platform's file dialog: Open takes several files, and Save asks before replacing one. Each answer
is told apart by its token:

| Token | What its answer does |
| --- | --- |
| `TOKEN_OPEN` | Opens each chosen drawing in a tab of its own |
| `TOKEN_SAVE_AS` | Saves the tab `dialog_key` names under the chosen path |
| `TOKEN_SAVE_CONTINUE` | Saves the same way, then continues the close; with nothing chosen or a failed save, ends it |
| `TOKEN_EXPORT` | Writes the page as a PNG; the dialog proposes the title less its last extension |
| `TOKEN_WAIT_FOR_PROMPT` | Posts `TOKEN_START_CLOSE_SAVE_AS` |
| `TOKEN_START_CLOSE_SAVE_AS` | Saves the closing tab, through Save As with `TOKEN_SAVE_CONTINUE` |

## The `.fdr` file

A drawing is JSON, written by `fd_document_write` with each member on a line of its own, two spaces a level. Here is
[order-platform.fdr](order-platform.fdr), cut to its first object and set more compactly:

```json
{
  "format": "fast-draw", "version": 2, "units": "0.01in, origin at page centre, y up",
  "page": {"width": 1100, "height": 850}, "paperColour": "#ffffff",
  "objects": [{
    "shape": "rectangle", "position": {"left": -525, "top": 390, "right": -150, "bottom": 330},
    "style": {
      "fill": {"visible": false, "colour": "#dce9fb", "gradient": false, "endColour": "#8fb8e8", "direction": "down"},
      "line": {"visible": false, "colour": "#1f4b7a", "width": 2, "startArrow": false, "endArrow": false},
      "text": {"colour": "#1f1f24", "size": 22}
    },
    "text": "Order platform"
  }]
}
```

An object's `"text"` is written only when it has a label. Reading (`read_document`) forgives what it can, and changes
the document only once every object has parsed:

- another `format` is `DD_MALFORMED`, and a `version` above `FD_FORMAT_VERSION` is `DD_UNSUPPORTED`; a file with no
  version is read;
- a missing or mistyped value falls back, an unknown key is ignored, and an unknown shape is a rectangle;
- the page is taken only when both its sides are above 0, each capped at `FD_MAX_PAGE` (10000); coordinates are
  clamped to ±1,000,000, far from where inflating a rectangle would overflow;
- a line's width is clamped to 0–50 (`FD_LINE_WIDTH_MAX`, the widest the sidebar and the agent set) and a label's
  size to 4–200.

`fd_document_load` refuses a path over 1024 bytes (`DD_TOO_LARGE`) and reads through `fd_read_file`, which checks
the path and then the opened file before reading a byte: a folder is `DD_IS_DIRECTORY`, anything else that is not a
file, such as a device or a pipe, `DD_UNSUPPORTED`, and a file over 64 MB (`FD_MAX_FILE`) `DD_TOO_LARGE`. A file that
ends before the size it had is read gives `DD_CHANGED`. A load clears the history, takes the path and marks the
drawing saved. `fd_document_save` writes through `fd_write_file_atomic`: a temporary file beside the target
(`sys_temp_file_beside`, `.tmp`), written, flushed and put in place by `sys_path_replace`, and deleted on any failure;
a short write is `DD_IO`. A save takes the path, marks the drawing saved and keeps the history.

## Export and print

`fd_render_document` rasters the page alone, at page × dpi / 100 pixels a side and no more than 32768
(`DD_TOO_LARGE`): BGRA, cleared to the paper's colour, through a 256 KB growable arena with `DRAW_KERNELS_BEST`. It
makes a text cache and a glyph atlas from the text host it is given, so the labels are set as on the canvas; with no
host they are left out. An export, on a job's thread, and a print each make the system's text engine for the page
(`fd_text_host_create`, fenced in `text_win.c`, `text_linux.c` and `text_macos.c`), since the window's is the
loop's alone. Export renders at `FD_EXPORT_DPI` (150), encodes with `lf_encode_png` and writes through
`fd_write_file_atomic`. Print, on Windows alone, renders at 200 dpi and scales the page to the printable area, keeping
its shape, centred; a page the printer's bitmap call does not take is abandoned (`AbortDoc`) and reported, not
ejected blank. It is refused (`DD_REFUSED`) in an agent session, where `file_print` is disabled so an agent's run of
it fails; a headless run skips it (`print_tab`), and cancelling its dialog reports nothing.

## Where this lives

| Subject | File | Symbols |
| --- | --- | --- |
| Changes | `document.c` | `fd_document_begin_change`, `fd_document_commit_change`, `fd_document_cancel_change`, `fd_document_add_all` |
| Undo and redo | `document.c` | `step`, `shrink_to_count`, `fd_document_undo`, `fd_document_redo` |
| Modified | `document.c`, `fd.h` | `changed`, `fd_document_modified`, `fd_document_mark_saved` |
| Reading and writing | `document.c` | `read_document`, `fd_document_load`, `fd_document_save`, `fd_document_write` |
| Files on disk | `document.c` | `fd_read_file`, `fd_write_file_atomic` |
| Values from JSON | `object.c`, `style.c` | `fd_object_from_json`, `fd_style_from_json` |
| Drags | `view.c` | `begin_drag_change`, `fd_view_left_down`, `fd_view_mouse_move`, `fd_view_left_up` |
| Cancelling | `view.c` | `fd_view_cancel_drag`, `fd_view_command` (`FD_CMD_CANCEL`) |
| Labels | `view.c` | `fd_view_begin_editing`, `fd_view_end_editing`, `fd_view_char`, `fd_view_key_down` |
| Style and clipboard | `view.c` | `fd_view_apply_style`, `fd_view_copy_text`, `fd_view_paste_text` |
| Coordinates | `view.c`, `geometry.c` | `fd_view_transform`, `fd_to_device`, `fd_to_doc`, `fd_rect_normalized` |
| Outlines and drawing | `path.c`, `render.c` | `fd_build_shape_path`, `fd_draw_objects`, `fd_render_document` |
| Reading a view | `app.c` | `after_view`, `fda_refresh` |
| Tabs | `app.c` | `first_tab_key`, `index_of_item`, `add_view`, `remove_tab`, `activate` |
| Closing | `app.c` | `close_tab`, `close_window`, `continue_closing`, `ask_to_save`, `prompt_heard`, `canvas_heard` |
| File dialogs | `app.c` | `ask_for`, `save_tab`, `export_tab`, `dialog_answered` |
| Starting | `main.c`, `app.c` | `is_test_switch`, `fda_config`, `app_start`, `open_command_line` |
| Export and print | `png.c`, `print_win.c`, `text_win.c` | `fd_export_png`, `fd_print_document`, `fd_text_host_create` |
| The allocator | `heap.c` | `fda_heap`, `fda_heap_usage_now` |
| Tests | `tests/` | `document_tests.c`, `view_tests.c`; `reactor_tests.c` runs the window headless |
