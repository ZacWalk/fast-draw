# fast-draw

[![Build](https://github.com/ZacWalk/fast-draw/actions/workflows/build.yml/badge.svg)](https://github.com/ZacWalk/fast-draw/actions/workflows/build.yml)

A small, fast vector drawing program for Windows and Linux, aimed at system
architecture diagrams and quick sketches. A C++20 application on
[libdesktop](https://github.com/ZacWalk/libdesktop): shapes are drawn as
libdesktop polygons, filled, bordered and shaded; the document tabs are
libdesktop's tab strip, and the sidebar, shape palette and colour controls are
app-owned drawing through the same draw context.

![fast-draw with a system diagram open, its Web app shape selected and the sidebar showing that shape's gradient fill](docs/screenshot.png)

## What it does

- **Shapes for diagrams** — rectangle, rounded, ellipse, decision, triangle,
  service, data, stage, database, component, document, note, cloud, actor, line
  and arrow. Click one in the palette and click or drag on the page, or drag it
  straight out of the palette.
- **Styling from the sidebar** — fill, a top-to-bottom or left-to-right
  gradient, line colour and width, arrow heads, and text colour and size, each
  colour picked from a grid of swatches beside the one pressed. Editing one
  control leaves the rest of a mixed selection alone; a tooltip names each.
- **Labels** — double-click or press <kbd>F2</kbd> to type directly on a shape.
- **Undo/redo, snapping and zoom** — up to 128 undo steps, snap to a 0.25" grid
  (<kbd>Alt</kbd> to override), zoom from 10% to 800%.
- **Files** — documents are readable JSON (`.fdr`), such as
  [docs/order-platform.fdr](docs/order-platform.fdr), the drawing above. Export
  to PNG, or print on Windows.
- **Agent mode** — `fast-draw -mcp` serves its window, out of sight, to an
  agent or a test over MCP, as every libdesktop application does
  ([libdesktop's agent mode](https://github.com/ZacWalk/libdesktop/blob/main/docs/agent.md)),
  naming the sidebar's tools and controls, with a tool of its own, `open`,
  which opens a drawing by its path.

## Building

### Windows

Requires Windows x64 and Visual Studio with the Desktop C++ workload. The
vendored [dd](https://github.com/ZacWalk/dd) runtime locates Visual Studio and
uses the CMake and Ninja that ship with it. libdesktop and
[libfiles](https://github.com/ZacWalk/libfiles) are fetched at the revisions
pinned in `cmake\dd-dependencies.json`, or taken from sibling `..\libdesktop`
and `..\libfiles` checkouts; libfiles builds only the PNG codec fast-draw needs.

```powershell
.\dd.ps1 build                   # both configurations
.\dd.ps1 test --label headless   # the gate, in both; --label fast-draw runs the same tests
.\dd.ps1 run                     # build Release, then wait for the app to exit
```

The gate runs the unit suite and, with the window out of sight,
`fast-draw-agent`, libdesktop's smoke test of the app's agent session, and
`fast-draw-agent-open` (`tests/agent_open.py`): the `open` tool, what the
commands ask of a session and the sidebar's names. Each prints its counts.
`ctest --preset x64-debug -L headless -V --no-tests=error` reruns it without
building (`x64-release` for Release); an unfiltered `.\dd.ps1 test` also opens
and closes the app's window.

### Linux

Requires x64 Linux with GCC 13 or later, CMake 3.24 or later and Ninja, and the
development packages libdesktop's Linux backend builds against: libcurl,
libjpeg-turbo, libmtp, Pango, fontconfig and FreeType, and the X11, Wayland and
audio headers SDL3 is built from source with ([libdesktop's platform
documentation](https://github.com/ZacWalk/libdesktop/blob/main/docs/platform.md#using-it)).
libdesktop and libfiles come as on Windows. dd builds no GUI application on
Linux, so CMake's presets do:

```sh
cmake --preset linux-debug                   # linux-release for Release, at -O3
cmake --build --preset linux-debug
ctest --preset linux-debug -L fast-draw      # the suite, then the app offscreen
./build/linux-debug/fast-draw
```

The label adds `fast-draw-offscreen`, the app run for three seconds over SDL's
offscreen video driver, with folders of its own for what it saves, then ended
with SIGTERM as a desktop session ends a program: it must quit cleanly. The
agent tests run over the same driver. Under WSL, a checkout on a Windows drive
builds faster from a tree on the Linux file system: configure with
`-B ~/.cache/fast-draw/linux-debug`, then use `cmake --build` and
`ctest --test-dir` on that directory.

Linux has no printing in libdesktop, so Print is not offered there. An X11
window shows the icon in `src/res/app-icon.bmp`; Wayland takes an application's
icon from its desktop launcher, and fast-draw installs none.

### Icon

`python tools\generate_icon.py` regenerates `src\res\fast-draw.ico`, in nine
desktop sizes, and `src\res\app-icon.bmp`, the 128-pixel bitmap Linux embeds,
from the pen-and-diagram vectors, with Python 3.9+'s standard library and the
vendored `tools\iconlib.py`. `--check` verifies them, and
`--output tmp\icon-128.png --size 128` writes another size.

## Credits

The drawing code descends from the Microsoft DrawCli sample by way of JTDraw, an
MFC application by Tao Zhu and Jian Zhu.

## Documentation

[AGENTS.md](AGENTS.md) — conventions for contributors and coding agents.

## License

[MIT](LICENSE). The executable includes
[libdesktop](https://github.com/ZacWalk/libdesktop) and
[libfiles](https://github.com/ZacWalk/libfiles), which are licensed under the
Mozilla Public License 2.0: anyone distributing the executable must tell its
recipients where to get their source code, including any changes made to it.
`tools/iconlib.py` is vendored from libdesktop under the same licence.
