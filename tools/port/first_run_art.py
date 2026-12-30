"""Draws the picture of a title's first-run page from its committed vector art.

    uv run --frozen --with pillow python external/psxport/tools/port/first_run_art.py

Run from the title root. ``packaging/linux/first-run-picture.svg`` is written as ``assets/first_run/picture.png``, beside the
``page.json`` with the page's accent and alignment, and committed: a build only compiles it in
(``cmake/first_run_page.cmake``). The page is a quiet place to choose a file, so every picture is toned down the same way.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from automation.process import ToolError  # noqa: E402
from PIL import Image, ImageEnhance  # noqa: E402
from port import app_icon, desktop_shortcut  # noqa: E402

PICTURE = desktop_shortcut.PACKAGING / "first-run-picture.svg"
PAGE = Path("assets") / "first_run"
PICTURE_WIDTH = 1600
SATURATION = 0.5
NIGHT = "#10131c"
NIGHT_SHARE = 0.5


def main() -> int:
    root = Path.cwd()
    out = root / PAGE / "picture.png"
    out.parent.mkdir(parents=True, exist_ok=True)
    try:
        app_icon.render(root / PICTURE, out, "-w", str(PICTURE_WIDTH))
    except ToolError as error:
        print(error, file=sys.stderr)
        return 1
    with Image.open(out) as drawn:
        muted = ImageEnhance.Color(drawn.convert("RGB")).enhance(SATURATION)
    Image.blend(muted, Image.new("RGB", muted.size, NIGHT), NIGHT_SHARE).save(out, optimize=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
