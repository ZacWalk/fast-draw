# fast-draw MCP server

`fast-draw -mcp [<drawing.fdr> ...]` serves fast-draw over the Model Context Protocol (MCP) on standard input and
output, out of sight, so an agent can open, create, inspect, edit, restyle, save and export diagrams and flowcharts.
Each drawing named opens in a tab of its own; with none named, one blank drawing opens. The protocol, the switches,
the generic tools, `-tool:` and the Python client are [libdesktop's docs/mcp.md](../../libdesktop/docs/mcp.md).

## Configuration

Register the program as a stdio MCP server: `build\x64-release\fast-draw.exe` on Windows,
`build/linux-release/fast-draw` on Linux, or `build/macos-release/fast-draw.app/Contents/MacOS/fast-draw` on macOS.
Add `write` to add and change shapes, save and export, and `capture` to take screenshots.

**VS Code (`.vscode/mcp.json`):**

```json
{
  "servers": {
    "fast-draw": {
      "type": "stdio",
      "command": "C:\\path\\to\\fast-draw.exe",
      "args": ["-mcp", "-mcp-allow:write,capture"]
    }
  }
}
```

**GitHub Copilot CLI (`%USERPROFILE%\.copilot\mcp-config.json`), Claude Desktop or Cursor:**

```json
{
  "mcpServers": {
    "fast-draw": {
      "type": "stdio",
      "command": "C:\\path\\to\\fast-draw.exe",
      "args": ["-mcp", "-mcp-allow:write,capture"]
    }
  }
}
```

Pass `-mcp-ui:visible` to watch the drawing change on the desktop.

## Permission tiers

- **(none)**: `open`, `drawing_new` and `drawing_inspect`, and libdesktop's reading tools: `status`, `diagnostics`,
  `help`, `list_windows`, `snapshot`, `wait_until_idle`, `log_read`, `job_wait` and `job_cancel`.
- **`write`**: `shape_add`, `shape_update`, `drawing_save` and `drawing_export`, and libdesktop's acting tools: `act`,
  `press`, `set_text`, `run_command`, `keys`, `type_text`, `resize_window` and `window_command`. Through them every
  command runs but `file_exit`; `file_save`, `file_save_as`, `file_export_as_png`, `file_print`, `edit_cut` and
  `edit_copy` carry the tier themselves.
- **`capture`**: `screenshot`; saving one to a file takes `write` too.
- **Refused** in every session: `file_exit`. Close standard input to end the session.

`file_print` is disabled in an agent's session, since the printer dialog would have nobody to answer it: running it
fails "that command is disabled now". So are `file_open`, `file_save_as`, `file_export_as_png`, and `file_save` for a
drawing with no file yet, while the window is out of sight or a file dialog is already open: use `open`,
`drawing_save` and `drawing_export`, which take a path.

While a dialog is open - the window's own, or a file dialog a person opened - every fast-draw tool but
`drawing_inspect` is refused: "A dialog is open: dismiss it first." An open file dialog is also listed as busy, so
`wait_until_idle` waits for it to be answered.
So it is while a person drags on the canvas: "The drawing is being dragged: try again when it is released."

## Generic tools

libdesktop's tools work fast-draw's one window:

- `snapshot` names the sidebar's tools `"Select"` and `"Text"`, its 16 shape tiles (`"Rectangle"`, `"Rounded"`,
  `"Decision"`, ...) and its style controls (`"Fill colour"`, `"Line width"`, `"Text size"`, ...); the tabs; and the
  canvas `"Drawing"`, whose value is the drawing's title, shape count and selection count. `act`'s `press` on a shape
  tile chooses that shape's tool, as a click does.
- `status` adds the number of tabs, whether the sidebar shows, and the active drawing's title, path, modified state,
  shape count and selection count. `open`, `drawing_new` and the acting tools answer with the same, and list the
  shapes' kinds and labels.
- `diagnostics` adds whether the sidebar shows, whether printing is available and whether the window is out of sight,
  and counts the tabs, the active drawing's shapes and selection, and fast-draw's heap: its live bytes and blocks, its
  peak and the allocations it refused.
- `help` has the topics `overview`, `tiers` and `shapes`.

## Application tools

| Tool | Tier | What it does |
| --- | --- | --- |
| `open` | read | Opens the drawing at the full `path` in a new tab; one that cannot be read opens no tab and says why |
| `drawing_new` | read | Opens a blank drawing in a new tab: `width`, `height` and `paper_colour` |
| `drawing_inspect` | read | The active drawing's title, page, paper, path and modified state, and every shape |
| `shape_add` | write | Adds a `shapes` array of 1 to 200, or one shape's fields, as one undoable edit |
| `shape_update` | write | Moves, resizes, reshapes, relabels, restyles, reorders or deletes the shape `id` |
| `drawing_save` | write | Saves the active drawing to `path`, which becomes its path, or to the path it has |
| `drawing_export` | write | Renders the active drawing to a PNG at `path`, at 150 dots per inch |

- `open` reads only a file of up to 64 MB: a folder, a device, a pipe or a larger file is refused before a byte is
  read, and a file that is not a drawing opens nothing.
- `drawing_new`'s `width` and `height` are 100 to 10000, 1100 by 850 unless given; its paper is `#ffffff` unless
  `paper_colour` says otherwise.
- `drawing_inspect` gives each shape's `id`, `shape`, `left`, `top`, `right`, `bottom`, `text`, `selected` and
  `style`, the style's colours as `#rrggbb`.
- `shape_add` answers with the new shapes' `ids`, and adds all of them or, when memory runs out, none. Each starts from
  the selected shape's style, or else the sidebar's defaults for new shapes; an `arrow` has a head at its end and a
  `line` none, unless the call says otherwise.
- `shape_update` takes `dx` and `dy` to move, bounds to resize, `shape`, `text`, style fields, `z_order` (`front`,
  `back`, `forward` or `backward`) or `delete: true`. Its ids come from `drawing_inspect` or `shape_add`, and a
  shape's id is never reused.

### Shapes and coordinates

A drawing's units are hundredths of an inch, with the origin at the page's centre and y pointing up: the default page
runs from -550 to 550 across and from -425 to 425 up.

- **Kinds**, in any case: the closed shapes `rectangle`, `roundRect`, `ellipse`, `diamond`, `triangle`, `hexagon`,
  `parallelogram`, `chevron`, `cylinder`, `component`, `document`, `note`, `cloud` and `actor`, and the lines `line`
  and `arrow`. `help` with the topic `shapes` lists them.
- **Bounds**, as all four of one form: `left`, `top`, `right` and `bottom`, `top` above `bottom` for a closed shape;
  `x1`, `y1`, `x2` and `y2`, a line from its start to its end; or `x` and `y`, the centre, with `width` and
  `height`. Any form fits any kind, and the first complete one in that order is taken. Coordinates are held within
  1,000,000 either way, as a file's are, and `shape_update`'s `dx` and `dy` are held to that too.
- **Style**, as fields beside the bounds: `fill`, `line` and `text_colour` as `#rrggbb`; `fill_end`, a gradient's
  second colour, with `gradient_direction` `down` or `right`; `"none"` turns off the fill, the gradient or the line.
  `line_width` is held to 1 to 50 and `font_size` to 6 to 72; `start_arrow` and `end_arrow` put heads on a `line` or
  an `arrow`.

## Example workflows

**An architecture diagram, saved and exported:**

1. `drawing_new` with `width=1100` and `height=700`.
2. `shape_add` with a `shapes` array: services as `hexagon`s, a database as a `cylinder`, a client as an `actor`, and
   `arrow`s between them.
3. `drawing_save` with `path="C:\\docs\\arch.fdr"`, then `drawing_export` with `path="C:\\docs\\arch.png"`.

**An existing drawing, refined:**

1. `open` with `path="C:\\docs\\order-platform.fdr"`, then `drawing_inspect` for its shapes' ids.
2. `shape_update` for each label, colour or position, then `drawing_save`, and `screenshot` to see the result.

**One call from the command line**, which may use every tier and prints its result as one line of JSON:

```powershell
.\dd.ps1 run docs\order-platform.fdr '-tool:drawing_inspect'
```

## Testing

`.\dd.ps1 test-debug -R fast-draw-agent` runs both agent tests. `fast-draw-agent` is libdesktop's smoke test
([Tests](../../libdesktop/docs/mcp.md#tests)). `fast-draw-agent-open` ([tests/agent_open.py](../tests/agent_open.py)),
registered where Python 3.9 is found, drives fast-draw's own tools: `open`, a missing file opening no tab, `status`,
the commands a reading session is refused, the sidebar's names in `snapshot`, `help` on shapes, `drawing_new`,
`shape_add`, `drawing_inspect`, `shape_update`, `drawing_save`, `drawing_export` writing a PNG, and a `write` session
running `edit_select_all` while `file_exit` stays refused.
