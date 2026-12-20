#!/usr/bin/env python3
"""fast-draw's agent session beyond libdesktop's generic tools: open shows a drawing by its path and answers with it,
one it cannot read leaves no tab, run_command respects each command's permission tier, and snapshot names the
sidebar's tools and style controls.

    agent_open.py <libdesktop's tools folder> <fast-draw>
"""

import json
import os
import sys
import tempfile

sys.dont_write_bytecode = True
sys.path.insert(0, sys.argv[1])

from mcp_client import McpError, Session, ToolError  # noqa: E402

DRAWING = {
    "format": "fast-draw",
    "version": 2,
    "objects": [
        {"shape": "hexagon", "position": {"left": -50, "top": 25, "right": 50, "bottom": -25}, "text": "Gateway"},
        {"shape": "arrow", "position": {"left": 60, "top": 0, "right": 160, "bottom": 0}},
    ],
}


def main():
    failures = []

    def check(ok, what):
        print(("PASS  " if ok else "FAIL  ") + what, flush=True)
        if not ok:
            failures.append(what)

    with tempfile.TemporaryDirectory() as root:
        path = os.path.join(root, "gateway.fdr")
        with open(path, "w", encoding="utf-8") as f:
            json.dump(DRAWING, f)

        try:
            with Session(sys.argv[2], timeout=60) as session:
                opened = session.call("open", {"path": path})
                view = opened.get("structuredContent", {})
                shapes = view.get("shapes", [])
                check(not opened.get("isError") and view.get("drawing") == "gateway.fdr" and view.get("tabs") == 2,
                      f"open shows the drawing in a tab of its own ({view.get('drawing')}, {view.get('tabs')} tabs)")
                check(view.get("shape_count") == 2 and shapes[:1] == [{"shape": "hexagon", "text": "Gateway"}],
                      f"and answers with its shapes ({shapes})")

                missing = session.call("open", {"path": os.path.join(root, "missing.fdr")})
                state = session.call("status", check=True)["structuredContent"]
                check(missing.get("isError") is True and state.get("tabs") == 2 and state.get("drawing") == "gateway.fdr",
                      f"a drawing it cannot read is an error, and leaves no tab ({state.get('tabs')} tabs)")

                # Read session: write/refused tools fail (run_command requires the write tier).
                save_res = session.call("run_command", {"command": "file_save"})
                copy_res = session.call("run_command", {"command": "edit_copy"})
                exit_res = session.call("run_command", {"command": "file_exit"})
                sel_res = session.call("run_command", {"command": "edit_select_all"})
                check(save_res.get("isError") is True and copy_res.get("isError") is True and
                      exit_res.get("isError") is True and sel_res.get("isError") is True,
                      "run_command is refused in a read session (write tier required)")

                # The sidebar's tools and style controls appear by name in the window's snapshot.
                snap = session.call("snapshot", {}, check=True)["structuredContent"]
                nodes = snap.get("nodes", [])
                by_name = {n.get("name", ""): n for n in nodes}
                check((by_name.get("Select", {}).get("state", 0) & 0x0010) != 0 and
                      "Rectangle" in by_name and "Fill colour" in by_name,
                      "the sidebar's tools and style controls are listed by name, the tool in use checked")

                code = session.close()
                check(code == 0, f"the end of input ends the session (exit code {code})")

            # Write-enabled session: create a diagram, add/update/delete shapes, save .fdr, export .png.
            with Session(sys.argv[2], allow="write,capture", timeout=60) as session:
                info = session.server.get("serverInfo", {})
                check(info.get("name") == "fast-draw", f"serverInfo names fast-draw ({info.get('name')})")
                help_shapes = session.call("help", {"topic": "shapes"}, check=True)
                check("hexagon" in help_shapes["content"][0]["text"], "help shapes topic lists shape kinds")

                session.call("drawing_new", {"width": 1000, "height": 600, "paper_colour": "#fafafa"}, check=True)
                added = session.call("shape_add", {
                    "shapes": [
                        {"shape": "roundRect", "x": -200, "y": 0, "width": 160, "height": 80, "text": "Client",
                         "fill": "#dce9fb", "line": "#1f4b7a"},
                        {"shape": "cylinder", "x": 200, "y": 0, "width": 140, "height": 90, "text": "DB",
                         "fill": "#e8f5e9"},
                        {"shape": "arrow", "x1": -115, "y1": 0, "x2": 125, "y2": 0, "text": "SQL"},
                    ]
                }, check=True)["structuredContent"]
                ids = added.get("ids", [])
                check(len(ids) == 3 and added.get("shape_count") == 3, f"shape_add creates batch of 3 shapes ({ids})")

                insp = session.call("drawing_inspect", {}, check=True)["structuredContent"]
                check(insp.get("page_width") == 1000 and len(insp.get("shapes", [])) == 3,
                      "drawing_inspect returns page size and full shape geometry")

                session.call("shape_update", {"id": ids[0], "dx": 20, "text": "Web Client", "fill": "#fff3cd"},
                             check=True)
                insp2 = session.call("drawing_inspect", {}, check=True)["structuredContent"]
                first = next(s for s in insp2["shapes"] if s["id"] == ids[0])
                check(first["text"] == "Web Client" and first["style"]["fill"] == "#fff3cd",
                      "shape_update updates label, position and style")

                # A refused argument leaves the shape as it was, though the ones before it were valid.
                refused = session.call("shape_update", {"id": ids[0], "dx": 50, "text": "Moved", "left": 0})
                insp_refused = session.call("drawing_inspect", {}, check=True)["structuredContent"]
                kept = next(s for s in insp_refused["shapes"] if s["id"] == ids[0])
                check(refused.get("isError") is True and kept == first,
                      f"a refused shape_update changes nothing ({kept.get('text')}, left {kept.get('left')})")

                out_fdr = os.path.join(root, "created.fdr")
                out_png = os.path.join(root, "created.png")
                session.call("drawing_save", {"path": out_fdr}, check=True)
                session.call("drawing_export", {"path": out_png}, check=True)
                check(os.path.exists(out_fdr) and os.path.getsize(out_fdr) > 50, "drawing_save writes .fdr file")
                with open(out_png, "rb") as pf:
                    check(pf.read(8) == b"\x89PNG\r\n\x1a\n", "drawing_export writes valid PNG")

                session.call("shape_update", {"id": ids[2], "delete": True}, check=True)
                insp3 = session.call("drawing_inspect", {}, check=True)["structuredContent"]
                check(insp3.get("shape_count") == 2, "shape_update delete removes shape")

                sel_write = session.call("run_command", {"command": "edit_select_all"})
                exit_write = session.call("run_command", {"command": "file_exit"})
                check(not sel_write.get("isError") and exit_write.get("isError") is True,
                      "write session runs edit_select_all via run_command while file_exit remains refused")

                code2 = session.close()
                check(code2 == 0, f"write session ends cleanly (exit code {code2})")
        except (McpError, ToolError, OSError) as e:
            check(False, f"the session ran: {e}")

    print(f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
