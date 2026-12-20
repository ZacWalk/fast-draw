# fast-draw

A C17 vector drawing app for 64-bit Windows, Linux and macOS. The `fd_` model uses libfiles for PNG; the `fda_` app
uses libdesktop's views. [dd's docs](../dd/README.md) hold the shared workspace rules.

## Commands

Run from the repository root: `.\dd.ps1 <command>` in PowerShell on Windows, `./dd <command>` on Linux and macOS.

| Task | Command |
| --- | --- |
| Build Debug and Release | `.\dd.ps1 build` (`debug` or `release` for one) |
| Test, headless | `.\dd.ps1 test-debug` (`test-release`, `test` for both); further arguments go to ctest |
| One suite, once built | `ctest --preset x64-debug -R fast-draw-document` |
| One case, once built | `.\build\x64-debug\tests\fast-draw-tests.exe "document.the_widest_line_survives_a_round_trip"` |
| List cases | `.\build\x64-debug\tests\fast-draw-tests.exe --list` prints `suite.case` names; patterns such as `"document.*"` select a suite |
| Sanitizers | `.\dd.ps1 asan -L headless`; its program is `build\x64-asan\exe\fast-draw.exe` |
| Format | `.\dd.ps1 fmt` formats `src` and `tests` |
| Analyse | `pwsh ..\tools\analyze.ps1 -Project fast-draw` over the Debug build; `-Tidy` runs `.clang-tidy` instead |
| Run | `.\dd.ps1 run [drawing.fdr ...]`: Release, on the CPU; `-gpu` [selects a GPU](../dd/docs/apps.md#rendering) |
| One agent call | `.\dd.ps1 run docs\order-platform.fdr '-tool:drawing_inspect'` |
| Icons | `python tools\generate_icon.py`; `--check` compares without writing |
| Remove the build folders | `.\dd.ps1 clean` |

On Linux and macOS use the `linux-*` and `macos-*` presets (`ctest --preset linux-debug`) and `/` in paths.
`.\dd.ps1 env` imports MSVC's environment into the current shell; there is no `./dd env`.

## Layout

- `src/fd.h` is the window-free model; `view.c` handles one tab's interaction, and `path.c` builds the 16 shape paths.
- `src/fd_app.h` is the window and job state; `main.c` alone is outside `fast-draw-lib`, which the tests link.
- `CMakeLists.txt` selects `src/print_win.c` on Windows and `src/print_none.c` elsewhere.
- `fast-draw-tests` has one `fast-draw-<suite>` CTest per suite; `tests/reactor_tests.c` starts the app offscreen.
- `tests/agent_open.py` drives an agent session; `tests/run-until-term.sh` tests SIGTERM on Linux and macOS.
- Only `fast-draw.ico`, `app-icon.bmp` and `app-icon.icns` are built from `src/res`; see [Icon](README.md#icon).

## Rules

- **The model knows no window:** no `fd_app.h` or libdesktop UI; file access goes through libdesktop's `sys`.
- **Tabs own views:** `fd_view_create` takes its document even on failure, and `fd_view_destroy` frees both.
- **Identity survives time:** find a tab again by `fda_app.keys`; a shape id is never reused.
- **Each edit is one change:** begin, then commit or cancel; nested changes group, no-ops add no step, and an open
  change blocks Undo ([changes and undo](docs/design.md#changes-and-undo)).
- **Drags and labels hold changes open:** cancel the drag and end the label before switching or closing a tab;
  end the label before saving, exporting, printing or a tool's edit ([rules](docs/design.md#what-ends-a-drag-or-a-label)).
- **The UI owns live drawings:** Open, Save and Export jobs own separate documents; Print is synchronous
  ([threads](docs/design.md#threads)).
- **Commands stay in order:** `fda_commands` has one row and tier per `fd_command` through `FD_CMD_APP_ABOUT`;
  `FD_CMD_CANCEL` belongs only to the canvas.
- **Errors follow the caller:** return `dd_status` and `dd_error` in the model, use `fda_error_message` and `fda_report`
  in the app (log only when headless or in an agent session), and `fail` in tools.
- **No unseen prompts:** headless or agent close commands keep a dirty drawing without asking; in those runs a
  window-close request proceeds ([tabs and closing](docs/design.md#tabs-and-closing)). Headless skips file dialogs
  and clipboard.
- **Tools take the narrowest tier:** call `refused_busy` in `agent.c` before acting; only `drawing_inspect` bypasses it.
- **`.fdr` is versioned JSON:** refuse newer versions, default missing or mistyped fields, and replace Save/Export
  targets through `fd_write_file_atomic` ([file format](docs/design.md#the-fdr-file)).

## Boundaries

- **Always:** make each edit one change; document any new tool, command or tier in [docs/mcp.md](docs/mcp.md).
- **Ask first:** `.fdr` format or `FD_FORMAT_VERSION`, a new tool or a tier change, pins in `cmake/dd-dependencies.json`, or `dd.h`.
- **Never:** call `malloc` or `free` outside `heap.c` (`fda_heap()`); use the caller's allocator or `pf_allocator()`.
- **Never:** edit dd's vendored headers (`include/dd.h`, `tests/dd_test.h`); `dd-h` checks them against
  [dd's master](../dd/docs/dd-h.md#changing-it).
- **Never:** call the OS from the model; use a [fenced file](../dd/docs/c.md#the-operating-system-and-fenced-files) chosen in CMake.
- **Never:** let tests touch the user's profile, registry, settings, clipboard, file dialogs or printer. Run app
  tests headless, writing only in private temp (`fd_test_temp_path` or the agent test's temp directory); prompt
  tests restore `a->headless` after use. See [what a test may touch](../dd/docs/testing.md#what-a-test-may-touch).
- **Never:** edit icons in `src/res` by hand; use `tools/generate_icon.py`.
- **Never:** add a blocking dialog; handle its answer asynchronously and find the tab again by key.

## Before finishing

1. Build: `.\dd.ps1 build`. Warnings are errors.
2. Run the affected suite or cases first, then `.\dd.ps1 test`.
3. Format: `.\dd.ps1 fmt`.
4. Run `.\dd.ps1 asan -L headless` and the [analyzer](../dd/docs/build.md#analysis); `alloc-sites` checks `src` and
   `tests` except `src/heap.c` and `tests/dd_test.h`.
5. After tool changes, check `fast-draw-agent-open` and `docs/mcp.md` against `agent.c`; after icon changes run
   `python tools\generate_icon.py --check`.
6. Report commands, failures and unchecked platforms; [CI](.github/workflows/build.yml) runs on Windows only.

## Documents

| Read | When |
| --- | --- |
| [README.md](README.md#linux-and-macos) | to build and run on Linux and macOS, or under WSL |
| [docs/design.md](docs/design.md) | before changing the document, undo, tabs, closing or files |
| [docs/mcp.md](docs/mcp.md) | before changing a tool, a tier or a command's name |
| dd: [C](../dd/docs/c.md), [memory](../dd/docs/memory.md), [threads](../dd/docs/threads.md) | before writing C, allocating, or moving work between threads |
| dd: [apps](../dd/docs/apps.md), [testing](../dd/docs/testing.md), [build](../dd/docs/build.md) | before changing views, commands, agent mode, tests, or build settings |
| libdesktop: [UI](../libdesktop/docs/ui.md), [platform](../libdesktop/docs/platform.md), [MCP](../libdesktop/docs/mcp.md) | for views and dialogs, the run and posts, or the agent session and its tools |
