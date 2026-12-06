# fast-draw MCP server

`fast-draw -mcp [<drawing.fdr> ...]` serves fast-draw over the Model Context
Protocol (MCP) on stdin and stdout so an agent can open, create, inspect, edit,
restyle, save and export architecture diagrams and flowcharts programmatically
without a visible window. The shared protocol, switches, generic window tools,
`-tool:` mode and Python client belong to
[libdesktop's docs/mcp.md](https://github.com/ZacWalk/libdesktop/blob/main/docs/mcp.md).

## Configuration

Register `fast-draw.exe` (or `./build/linux-release/fast-draw` on Linux/macOS)
as a stdio MCP server. Add `write` to create/edit/save/export drawings, and
`capture` to take screenshots of the canvas.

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

Pass `-mcp-ui:visible` to watch diagrams appear live on the desktop.

## Permission tiers

| Tier | Allows in fast-draw |
|------|---------------------|
| (none) | `status`, `help`, `ui_state`, `ui_controls`, `command_list`, `command_run` (Undo/Redo, Select, Zoom, Sidebar), `open`, `drawing_new`, `drawing_inspect`, `diagnostics`, `log_read` |
| `write` | `shape_add`, `shape_update`, `drawing_save`, `drawing_export`, `ui_act`, `ui_input`, and commands that write files, print or modify the clipboard (`file_save`, `file_save_as`, `file_export_png`, `file_print`, `edit_cut`, `edit_copy`) |
| `capture` | `screenshot` |
| Refused | `file_exit` (left to a user watching `-mcp-ui:visible`; close stdin to end the session) |

## Application tools

| Tool | Tier | Purpose |
|------|------|---------|
| `open` | `read` | Opens a `.fdr` drawing in a new tab |
| `drawing_new` | `read` | Creates a blank drawing tab with optional `width`, `height` (0.01-inch units, default `1100 × 850`) and `paper_colour` |
| `drawing_inspect` | `read` | Returns page size, paper colour, path and every shape's numeric `id`, `shape`, bounds, `text`, `selected` state and full `style` |
| `shape_add` | `write` | Adds one shape or a batch (`shapes` array) in a single undoable edit, returning created shape `ids` |
| `shape_update` | `write` | Moves (`dx`/`dy`), resizes, changes kind/text/style/`z_order` (`front`/`back`/`forward`/`backward`), or deletes (`delete: true`) a shape by `id` |
| `drawing_save` | `write` | Saves the active drawing as `.fdr` JSON to `path` (or its existing path) |
| `drawing_export` | `write` | Renders and writes the active drawing as a PNG to `path` |

### Shape kinds and coordinates

Document coordinates use **0.01-inch units**, origin `(0, 0)` at the page
centre, **Y pointing up** (default page `1100 × 850`: X in `-550..550`, Y in
`-425..425`):

- **Closed shapes** (`x`/`y`/`width`/`height` or `left`/`top`/`right`/`bottom`):
  `rectangle`, `roundRect`, `ellipse`, `diamond`, `triangle`, `hexagon`,
  `parallelogram`, `chevron`, `cylinder`, `component`, `document`, `note`,
  `cloud`, `actor`.
- **Linear shapes** (`x1`/`y1`/`x2`/`y2` or `left`/`top`/`right`/`bottom`):
  `line`, `arrow`.
- **Colours**: `#rrggbb`, or `"none"` to disable fill, gradient or line.

## Example workflows

**Generate a system architecture diagram and export it as PNG:**

1. Call `drawing_new` (`width=1100, height=700`).
2. Call `shape_add` with a `shapes` array placing services (`hexagon`), a database (`cylinder`), a client (`actor`) and connecting `arrow`s.
3. Call `drawing_save` (`path="C:\\docs\\arch.fdr"`) and `drawing_export` (`path="C:\\docs\\arch.png"`).

**Inspect and refine an existing `.fdr` diagram:**

1. Call `open` (`path="C:\\docs\\order-platform.fdr"`) and `drawing_inspect`.
2. Call `shape_update` to adjust labels, colours or positions, then `drawing_save` and `screenshot` to review visually.

## Testing

```powershell
.\dd.ps1 test -L headless               # runs fast-draw-tests, fast-draw-agent and fast-draw-agent-open
```

`fast-draw-agent` runs libdesktop's smoke test and `fast-draw-agent-open`
([tests/agent_open.py](../tests/agent_open.py)) exercises `open`,
`drawing_new`, `drawing_inspect`, `shape_add`, `shape_update`, `drawing_save`,
`drawing_export`, command tiers and sidebar controls headlessly.
