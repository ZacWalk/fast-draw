#!/usr/bin/env python3
"""fast-draw's agent session beyond libdesktop's generic tools: open shows a drawing by its path and answers with it,
one it cannot read leaves no tab, command_list says what each command needs of the session, and ui_controls names
the sidebar's tools and controls.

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
                state = session.call("ui_state", check=True)["structuredContent"]
                check(missing.get("isError") is True and state.get("tabs") == 2 and state.get("drawing") == "gateway.fdr",
                      f"a drawing it cannot read is an error, and leaves no tab ({state.get('tabs')} tabs)")

                commands = session.call("command_list", check=True)["structuredContent"]["commands"]
                needs = {c["name"]: c.get("needs", "") for c in commands}
                check(needs.get("file_save") == "write" and needs.get("edit_copy") == "write" and
                      needs.get("file_exit") == "refused" and needs.get("edit_undo") == "",
                      "saving and copying need write, Exit is refused and undoing needs nothing")

                # The sidebar is drawn by the app, which names its tools and controls to the session.
                controls = session.call("ui_controls", {"limit": 500}, check=True)["structuredContent"]["controls"]
                named = {c["id"]: c for c in controls}
                check(named.get("window/button/Select", {}).get("checked") is True and
                      "window/button/Rectangle" in named and "window/button/Fill colour" in named,
                      "the sidebar's tools and style controls are listed by name, the tool in use checked")

                code = session.close()
                check(code == 0, f"the end of input ends the session (exit code {code})")
        except (McpError, ToolError, OSError) as e:
            check(False, f"the session ran: {e}")

    print(f"{len(failures)} failed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
