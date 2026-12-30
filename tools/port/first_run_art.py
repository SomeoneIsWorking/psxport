"""Draws the picture of a title's first-run page from its committed vector art.

    uv run --frozen python external/psxport/tools/port/first_run_art.py

Run from the title root. ``packaging/linux/first-run-picture.svg`` is written as ``assets/first_run/picture.png`` and
committed: a build only compiles it in (``cmake/first_run_page.cmake``). The page is a plain place to choose a file, so the
drawing itself is faint: a dark, misty scene in few colours, no outlines, nothing that catches the eye, and only silhouettes behind the words.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from automation.process import ToolError  # noqa: E402
from port import app_icon, desktop_shortcut  # noqa: E402

PICTURE = desktop_shortcut.PACKAGING / "first-run-picture.svg"
PAGE = Path("assets") / "first_run"
PICTURE_WIDTH = 1600


def main() -> int:
    root = Path.cwd()
    out = root / PAGE / "picture.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    try:
        app_icon.render(root / PICTURE, out, "-w", str(PICTURE_WIDTH))
    except ToolError as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
