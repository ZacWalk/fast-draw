# AGENTS.md

fast-draw is a vector drawing application for 64-bit Windows and Linux, built
on libdesktop's `ui` library and libfiles' PNG codec; CMake refuses to
configure for any other platform. [README.md](README.md) covers its features
and building.

## Build and verify

**`.\dd.ps1 test --label fast-draw` is the gate** on Windows (`headless` runs
the same tests). It builds both configurations and runs the `fast-draw-tests`
CTest target, which uses the small harness in `tests/test_framework.h`, and the
agent tests: `fast-draw-agent`, libdesktop's smoke test of the app's agent
session, and `fast-draw-agent-open`, which drives the `open` tool and checks
what the commands ask of a session and the sidebar's names
(`tests/agent_open.py`). dd builds no GUI application on Linux, where the gate
is the `linux-debug` and `linux-release` presets through `cmake --preset`,
`cmake --build --preset` and `ctest --preset <preset> -L fast-draw`; there the
label adds `fast-draw-offscreen`, the app run over SDL's offscreen driver and
ended with SIGTERM.

- Everything except `src/main.cpp` builds into the `fast-draw-lib` static
  library, which both the app and the tests link; add new sources there.
- `dd.ps1` and `.dd/` are vendored [dd](https://github.com/ZacWalk/dd) without
  local changes, with hashes in [docs/dd-upstream.json](docs/dd-upstream.json).
  App settings are in `dd.psd1`. libdesktop and libfiles are pinned in
  `cmake/dd-dependencies.json`; sibling `..\libdesktop` and `..\libfiles`
  checkouts replace the pins. dd documents its
  [two modes](https://github.com/ZacWalk/dd/blob/main/docs/mcp.md#two-modes)
  and [command set](https://github.com/ZacWalk/dd/blob/main/docs/cli.md#commands).

## Conventions

- The app target and the CTest label are both `fast-draw`.
- `main.cpp` owns `main` and returns `platform::run`. `MainWindow` is a
  `ui::shell`: libdesktop provides the window, the menu bar over the content,
  accelerators, placement, input, dialogs, DPI and presentation. Below the menu
  bar, one content element lays out the tab strip, sidebar and active view and
  hands the sidebar and the view their pointer input; the tab strip is
  libdesktop's (`ui::make_tab_strip`, configured in `src/tab_bar.cpp`), a
  control the frame gives the pointer over it. The sidebar's tools and controls
  explain themselves in libdesktop's tooltips (`ui::command_tooltips`), and a
  colour is picked from `ColourPicker`, a grid of swatches the content draws
  over itself beside what asked for it, closed by Escape or a press elsewhere.
- A menu command's enabled and checked state comes from its `update`
  (`MainWindow::UpdateCommand`), asked for as a menu shows it, a key runs it or
  an agent reads it, never on every change: Paste's reads the clipboard.
- The agent mode is libdesktop's
  ([docs/agent.md](https://github.com/ZacWalk/libdesktop/blob/main/docs/agent.md)):
  every argument but its switches is a drawing to open. `MainWindow` adds the
  `open` tool, since a session cannot answer File > Open's picker, says in
  `agent_commands` what each command needs - saving, export and printing
  `write`, as do Cut and Copy, and Exit is refused - lists the sidebar's tools
  and controls and the colour picker's swatches as buttons (`agent_targets`),
  and describes the drawing in `agent_view`. A save prompt nobody answers, as
  none is in a session, saves nothing and keeps the document open, and Print
  shows no printer dialog there, as libdesktop shows no picker.
- Everything is drawn with the window's `render::draw_context`: each closed
  contour of a shape is a polygon with its fill, linear gradient and border,
  arrow heads are filled polygons, and text goes through the context. Curves
  are flattened in `src/path.cpp`, whose paths also answer hit tests. Open lines
  are a round-ended polygon a segment (`ui::DrawPath`), cheaper than
  `draw_polyline` for a long path of many segments.
- PNG export and printing draw the same code into a software surface
  (`RenderDocument` in `src/view.cpp`).
- Reading a style ignores keys and values it does not know: a document that
  carries dashes, round joins, bold or italic opens without them, and a
  diagonal gradient runs down.
- `src/print_backend.cpp` holds the only Windows SDK code, the printer dialog
  and printer DC, and is built on Windows alone: elsewhere
  `platform::can_print()` is false, Print is hidden and
  `src/print_backend_unavailable.cpp` prints nothing. Other code has no
  `#ifdef _WIN32`.
- A `std::filesystem::path` meets the UTF-16 model and libdesktop's UTF-8 paths
  through `PathToUtf8`, `PathToUtf16` and `PathFromUtf8` in `src/utf8.h`, never
  through `path::wstring`, which is UTF-32 outside Windows.
- libfiles owns PNG encoding and the zlib/libpng recipe. Do not add a codec
  recipe or a second PNG implementation.
- Documents and the clipboard are JSON through libdesktop's RapidJSON
  (`libdesktop/core/json.h`); `src/json_io.h` adds what it lacks: parsing
  that throws, the two-space writer whose member order is the order written,
  and type-checked readers with fallbacks. Do not add a second JSON
  implementation.
- `.clang-format` is the layout: tabs, Allman braces, 120 columns.
  `.\dd.ps1 fmt` applies it to `include`, `src` and `tests` only (all of
  fast-draw's C++), and finds clang-format only on PATH; Visual Studio
  installs one in `VC\Tools\Llvm\x64\bin`. Data tables keep their hand layout
  between `// clang-format off` and `// clang-format on`.
- Every target builds with no warnings in Debug and Release, at `/W4` with MSVC
  and `-Wall -Wextra` with GCC, and `.clang-tidy` names the bug-finding and
  performance checks the code is kept clean against; a deliberate exception is
  a `// NOLINT(check): reason` on its line.
