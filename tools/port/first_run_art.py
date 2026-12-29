"""Draws the pictures of a title's first-run page from its committed vector art.

    uv run --frozen python external/psxport/tools/port/first_run_art.py

Run from the title root. The picture is ``packaging/linux/first-run-picture.svg``; the emblem is what stands in front of
the tile in the title's icon. Both are written as PNG into ``assets/first_run``, beside the ``page.json`` with the page's
accent and alignment, and committed: a build only compiles them in (``cmake/first_run_page.cmake``).
"""

from __future__ import annotations

import sys
from pathlib import Path
from xml.etree import ElementTree

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from automation.process import ToolError  # noqa: E402
from PIL import Image  # noqa: E402
from port import app_icon, desktop_shortcut  # noqa: E402

PICTURE = desktop_shortcut.PACKAGING / "first-run-picture.svg"
PAGE = Path("assets") / "first_run"
PICTURE_WIDTH = 1600
EMBLEM_HEIGHT = 640
SVG = "http://www.w3.org/2000/svg"


def emblem(icon: Path) -> str:
    """The icon without its tile: every icon draws the background, the `light` over it, then the art, and last the rim."""
    ElementTree.register_namespace("", SVG)
    root = ElementTree.parse(icon).getroot()
    tile = root.find(f"{{{SVG}}}g[@clip-path='url(#tile)']")
    layers = list(tile) if tile is not None else []
    light = next((at for at, layer in enumerate(layers) if layer.get("fill") == "url(#light)"), None)
    if light is None:
        raise ToolError(f"{icon} has no tile with a light over its background")
    for shape in list(root):
        if shape.tag != f"{{{SVG}}}defs":
            root.remove(shape)
    root.extend(layers[light + 1:])
    return ElementTree.tostring(root, encoding="unicode")


def main() -> int:
    root = Path.cwd()
    work = root / "scratch" / "first_run_art"
    work.mkdir(parents=True, exist_ok=True)
    (root / PAGE).mkdir(parents=True, exist_ok=True)
    try:
        app_icon.render(root / PICTURE, root / PAGE / "picture.png", "-w", str(PICTURE_WIDTH))
        front = work / "emblem.svg"
        front.write_text(emblem(desktop_shortcut.resolve(root).icon), encoding="utf-8")
        drawn = work / "emblem.png"
        app_icon.render(front, drawn, "-h", str(EMBLEM_HEIGHT), "--export-area-drawing")
        # resvg's area counts the room a shadow might take; the page fits the emblem by its edges.
        with Image.open(drawn) as image:
            image.crop(image.getchannel("A").getbbox()).save(root / PAGE / "emblem.png", optimize=True)
    except ToolError as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
