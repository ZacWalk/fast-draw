# fast-draw

[![Build](https://github.com/ZacWalk/fast-draw/actions/workflows/build.yml/badge.svg)](https://github.com/ZacWalk/fast-draw/actions/workflows/build.yml)

A small, fast vector drawing app for system diagrams and quick sketches on
Windows, Linux and macOS. Drag shapes onto the page, connect them with arrows,
and keep several drawings open in tabs.

![Fast Draw showing the Order Platform diagram beside its four-column shape palette and styling controls](docs/screenshot.png)

## What it does

- **Shapes for diagrams** — rectangle, rounded, ellipse, decision, triangle,
  service, data, stage, database, component, document, note, cloud, actor, line
  and arrow. Drag a shape preview from the sidebar to place it, or click it
  first and then click or drag on the page.
- **Styling from the sidebar** — fill, a top-to-bottom or left-to-right
  gradient, line colour and width, arrow heads, and text colour and size.
  Scroll the sidebar to reach lower controls in a small window.
  Editing one control leaves the rest of a mixed selection alone.
- **Labels** — double-click a shape or select it and press <kbd>F2</kbd> to edit its label.
  <kbd>Enter</kbd> or <kbd>Esc</kbd> finishes editing; <kbd>Tab</kbd> or <kbd>Shift</kbd>+<kbd>Tab</kbd> finishes it
  and moves focus.
- **Undo/redo, snapping and zoom** — up to 128 undo steps, snap to a 0.25" grid
  (hold <kbd>Alt</kbd> as you drop to place freely), zoom from 10% to 800%.
- **Drawings and export** — Exit asks about each unsaved drawing. Drawings are readable JSON (`.fdr`), such as
  [docs/order-platform.fdr](docs/order-platform.fdr), the drawing above. Export
  to PNG, or print on Windows.
- **MCP server** — `fast-draw -mcp` serves its window, out of sight, over MCP
  ([docs/mcp.md](docs/mcp.md) and
  [libdesktop's docs/mcp.md](../libdesktop/docs/mcp.md)):
  agents can open, create, inspect, add/update/delete shapes, save `.fdr` files
  and export PNGs directly.

## Building

`dd.ps1` on Windows and `./dd` on Linux and macOS drive CMake's presets
([dd's wrappers](../dd/docs/build.md#the-wrappers)). For a sanitizer run, use
`.\dd.ps1 asan -L headless` on Windows or `./dd asan -L headless` on Linux and
macOS: the `x64-asan`, `linux-asan` and `macos-asan` presets build Debug with
AddressSanitizer (and fatal UBSan with GCC) over the app, its tests and its
dependencies, and put the program in `build/<preset>/exe`.

### Windows

Requires 64-bit Windows and Visual Studio with its x64 MSVC tools. `dd.ps1`
finds Visual Studio with `vswhere` and imports its developer environment before
it runs CMake (3.24 or later) and Ninja. [libdesktop](../libdesktop/README.md)
and [libfiles](../libfiles/README.md) are fetched at the revisions pinned in
`cmake\dd-dependencies.json`, or taken from sibling `..\libdesktop` and
`..\libfiles` checkouts; libfiles builds only the PNG codec fast-draw needs.

```powershell
.\dd.ps1 build              # both configurations
.\dd.ps1 test -L headless   # the gate, in both; -L fast-draw runs the same tests
.\dd.ps1 run                # build Release, then launch the app
```

The gate runs the nine C suites (`fast-draw-<suite>`), `dd-h` and, where Python
3.9 or later is found, `fast-draw-agent` (libdesktop's smoke test of the app's
agent session) and `fast-draw-agent-open` (`tests/agent_open.py`).
`ctest --preset x64-debug -L headless` reruns it without building (`x64-release`
for Release).

### Linux and macOS

Linux needs GCC, CMake 3.24 or later, Ninja and the packages libdesktop's Linux
backend builds against ([libdesktop's README](../libdesktop/README.md#building-and-testing));
macOS needs the Xcode Command Line Tools, CMake and Ninja, and the app runs on
macOS 14 or later. Both build with `./dd` or CMake's presets (`linux-debug`,
`linux-release`, `macos-debug`, `macos-release`):

```sh
cmake --preset linux-debug                   # or linux-release / macos-debug / macos-release
cmake --build --preset linux-debug
ctest --preset linux-debug -L fast-draw      # unit, dd-h, agent tests, and offscreen shutdown
./build/linux-debug/fast-draw                # macOS: ./build/macos-debug/fast-draw.app/Contents/MacOS/fast-draw
```

Off Windows the label adds `fast-draw-offscreen`: the app run over SDL's
offscreen video driver on Linux, or its dummy driver on macOS, with folders of
its own for what it saves, then ended with SIGTERM as a desktop session ends a
program: it must end by itself, with status 0. The agent tests and the
`style_panel` and `reactor` suites run over the same driver. Under WSL, a
checkout on a Windows drive builds faster from a tree on the Linux file system:
configure with `-B ~/.cache/fast-draw/linux-debug`, then use `cmake --build` and
`ctest --test-dir` on that directory.

Print is available only on Windows.

### Icon

`python tools\generate_icon.py` regenerates `src\res\fast-draw.ico`, in nine
desktop sizes, `src\res\app-icon.icns` (macOS), and `src\res\app-icon.bmp`, the
128-pixel bitmap that is the window's icon off Windows, from the
pen-and-diagram vectors, with Python 3.9+'s standard library and the vendored
`tools\iconlib.py`. `--check` verifies them, and
`--output tmp\icon-128.png --size 128` writes another size.

## Credits

The drawing code descends from the Microsoft DrawCli sample by way of JTDraw, an
MFC application by Tao Zhu and Jian Zhu.

## Documentation

- [docs/design.md](docs/design.md) — the document, its changes and undo, tabs, closing and files.
- [docs/mcp.md](docs/mcp.md) — registering and driving fast-draw as an MCP server.
- [AGENTS.md](AGENTS.md) — conventions for contributors and coding agents.

## License

[MIT](LICENSE). The executable includes
[libdesktop](../libdesktop/README.md) and
[libfiles](../libfiles/README.md), which are licensed under the
Mozilla Public License 2.0: anyone distributing the executable must tell its
recipients where to get their source code, including any changes made to it.
`tools/iconlib.py` is vendored from libdesktop under the same licence.
