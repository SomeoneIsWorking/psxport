"""Makes the button font from port-assets' sets of button pictures drawn by people: each picture's shapes, as drawn, become a glyph.

The packs are Kenney's Input Prompts (CC0, the kenney-* sets) and Zacksly's controller prompts (CC BY 3.0, zacksly-*). Writes
assets/rml/ButtonPrompts.ttf with the packs' licences, and runtime/psx/input/button_prompts.inc, the list psx::input::packGlyph reads: the
picture's name, its codepoint, its colour, and whether it has a second, coloured part (the lit arm of a d-pad, the button meant on a
mouse), which is the next codepoint. The first part of such a picture has no width, so the two set as text lie on each other.

    uv run --frozen --group dev python tools/prompt_font.py
"""

from __future__ import annotations

import json
import math
import re
import shutil
import sys
from pathlib import Path
from xml.etree import ElementTree

from fontTools.fontBuilder import FontBuilder
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.reverseContourPen import ReverseContourPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.svgLib.path import parse_path

ROOT = Path(__file__).resolve().parents[1]
SETS = ROOT / "vendor" / "port-assets" / "sets"
NAMES = ("kenney-keyboard", "kenney-nintendo", "kenney-playstation", "kenney-xbox",
         "zacksly-nintendo", "zacksly-playstation", "zacksly-xbox")
RML = ROOT / "assets" / "rml"
FONT = RML / "ButtonPrompts.ttf"
LICENCES = {"kenney-xbox": "ButtonPrompts-Kenney-CC0.txt", "zacksly-xbox": "ButtonPrompts-Zacksly-CC-BY.txt"}
TABLE = ROOT / "runtime" / "psx" / "input" / "button_prompts.inc"

# What a prompt can show of a controller; keyboard and mouse pictures are all taken.
PAD = ("face_a", "face_b", "face_x", "face_y", "lb", "rb", "lt", "rt", "ls", "rs", "menu", "view",
       "dpad_up", "dpad_down", "dpad_left", "dpad_right")

FIRST = 0x100000  # private use, plane 16
EM = 2048
# The box of a set's pictures, and how much larger than Kenney's they are drawn for a face button as large as Kenney's.
BOXES = {"kenney": (64, 1.0), "zacksly": (512, 1.26)}
# The box stands on the line as PromptFont's buttons do: its middle at 0.29 em.
MIDDLE = round(0.29 * EM)
ASCENT, DESCENT = round(0.93 * EM), round(-0.27 * EM)
WHITE = "#FFFFFF"
ACCENT = "#E73246"
CURVE_STEPS = 6  # the straight pieces of a curve in a line made a shape
SVG = "{http://www.w3.org/2000/svg}"


Contour = list[tuple[str, tuple]]  # a recording pen's calls from moveTo to closePath


def contours(outline: str) -> list[Contour]:
    pen = RecordingPen()
    parse_path(outline, pen)
    found: list[Contour] = []
    for call, points in pen.value:
        if call == "moveTo":
            found.append([])
        found[-1].append((call, points))
    for contour in found:
        if contour[-1][0] == "endPath":
            contour[-1] = ("closePath", ())
    return found


def flattened(contour: Contour) -> list[tuple[float, float]]:
    points: list[tuple[float, float]] = []
    for call, corners in contour:
        if call in ("moveTo", "lineTo"):
            points.append(corners[0])
        elif call in ("curveTo", "qCurveTo"):
            hull = [points[-1], *corners]
            for step in range(1, CURVE_STEPS + 1):
                part, line = step / CURVE_STEPS, hull
                while len(line) > 1:
                    line = [(p[0] + (q[0] - p[0]) * part, p[1] + (q[1] - p[1]) * part) for p, q in zip(line, line[1:])]
                points.append(line[0])
    kept = [point for at, point in enumerate(points) if math.dist(point, points[at - 1]) > 0.05]
    return kept


def area(points: list[tuple[float, float]]) -> float:
    return sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(points, points[1:] + points[:1])) / 2


def polygon(points: list[tuple[float, float]]) -> Contour:
    return [("moveTo", (points[0],)), *(("lineTo", (point,)) for point in points[1:]), ("closePath", ())]


def stroked(contour: Contour, width: float) -> list[Contour]:
    """A closed smooth line this wide: its outer edge and, the other way round, its inner one."""
    points = flattened(contour)
    edges = []
    for side in (width / 2, -width / 2):
        edge = []
        for at, (x, y) in enumerate(points):
            before, after = points[at - 1], points[(at + 1) % len(points)]
            along = math.dist(before, after)
            edge.append((x + (after[1] - before[1]) / along * side, y - (after[0] - before[0]) / along * side))
        edges.append(edge)
    outer, inner = sorted(edges, key=lambda edge: -abs(area(edge)))
    return [polygon(outer if area(outer) > 0 else outer[::-1]), polygon(inner if area(inner) < 0 else inner[::-1])]


def filled(outline: str) -> list[Contour]:
    """The contours, turned so that the largest runs as every other shape's does: where shapes overlap, they add up."""
    found = contours(outline)
    if area(flattened(max(found, key=lambda contour: abs(area(flattened(contour)))))) > 0:
        return found
    turned = RecordingPen()
    reverse = ReverseContourPen(turned)
    for contour in found:
        for call, points in contour:
            getattr(reverse, call)(*points)
    split: list[Contour] = []
    for call, points in turned.value:
        if call == "moveTo":
            split.append([])
        split[-1].append((call, points))
    return split


def shape_contours(shape: ElementTree.Element, style: dict[str, str]) -> list[Contour]:
    kind, at = shape.tag.removeprefix(SVG), shape.attrib
    width = float(style.get("stroke-width", "1").removesuffix("px")) if style.get("stroke", "none") != "none" else 0
    if "transform" in at or "rx" in at or "ry" in at:
        raise SystemExit("prompt_font: a turned or rounded shape these pictures did not have")
    if kind == "line":
        (x1, y1), (x2, y2) = ((float(at[f"x{end}"]), float(at[f"y{end}"])) for end in (1, 2))
        length = math.dist((x1, y1), (x2, y2))
        dx, dy = (y2 - y1) / length * width / 2, (x1 - x2) / length * width / 2
        corners = [(x1 + dx, y1 + dy), (x2 + dx, y2 + dy), (x2 - dx, y2 - dy), (x1 - dx, y1 - dy)]
        return [polygon(corners if area(corners) > 0 else corners[::-1])]
    if kind == "polygon":
        outline = "M" + at["points"] + "z"
    elif kind == "rect":
        outline = "M{x} {y}h{width}v{height}h-{width}z".format(**{"x": 0, "y": 0} | at)
    else:
        outline = at["d"]
    result = filled(outline) if style.get("fill") != "none" else []
    if width:
        for contour in contours(outline):
            result += stroked(contour, width)
    return result


def draw(parts: list[Contour], pack: str):
    box, larger = BOXES[pack]
    scale = EM / box * larger
    pen = TTGlyphPen(None)
    # Curves of the third degree become the second's, to within a 2000th of the box.
    curves = Cu2QuPen(pen, max_err=1.0)
    place = TransformPen(curves, (scale, 0, 0, -scale, (EM - box * scale) / 2, MIDDLE + box / 2 * scale))
    for contour in parts:
        for call, points in contour:
            getattr(place, call)(*points)
    return pen.glyph()


def picture(name: str, file: Path) -> tuple[str, list[Contour], list[Contour]]:
    """The colour of the main part, its contours and the coloured part's."""
    root = ElementTree.parse(file).getroot()
    classes: dict[str, dict[str, str]] = {}
    for selectors, rules in re.findall(r"([^{}]+)\{([^}]*)\}", "".join(node.text or "" for node in root.iter(f"{SVG}style"))):
        for selector in selectors.split(","):
            classes.setdefault(selector.strip().removeprefix("."), {}).update(
                rule.split(":", 1) for rule in rules.split(";") if rule)
    parts: dict[str, list[Contour]] = {}
    for shape in root.iter():
        kind = shape.tag.removeprefix(SVG)
        if kind in ("svg", "g", "defs", "style", "title"):
            continue
        if kind not in ("path", "polygon", "rect", "line"):
            raise SystemExit(f"prompt_font: {name} has a {kind}")
        style = classes.get(shape.attrib.get("class", ""), {}) | {
            key: value for key, value in shape.attrib.items() if key in ("fill", "stroke", "stroke-width")}
        colour = style["fill"] if style.get("fill", "none") != "none" else style["stroke"]
        colour = "#" + "".join(2 * digit for digit in colour[1:]) if len(colour) == 4 else colour
        parts.setdefault(colour.upper(), []).extend(shape_contours(shape, style))
    if len(parts) == 1:
        colour, shapes = next(iter(parts.items()))
        return colour, shapes, []
    if set(parts) != {WHITE, ACCENT}:
        raise SystemExit(f"prompt_font: {name} is drawn in {sorted(parts)}")
    return WHITE, parts[WHITE], parts[ACCENT]


def main() -> int:
    glyphs = {".notdef": TTGlyphPen(None).glyph()}
    widths = {".notdef": (EM, 0)}
    codes: dict[int, str] = {}
    rows = []
    for set_name in NAMES:
        everything = json.loads((SETS / set_name / "set.json").read_text())["glyphs"]
        for glyph in everything if set_name.endswith("-keyboard") else PAD:
            name = f"{set_name}/{glyph}"
            colour, main_part, second = picture(name, SETS / set_name / f"{glyph}.svg")
            code = FIRST + 2 * len(rows)
            for offset, paths in enumerate((main_part, second)):
                if not paths:
                    continue
                label = f"u{code + offset:06X}"
                glyphs[label] = draw(paths, set_name.split("-")[0])
                widths[label] = (0 if second and offset == 0 else EM, 0)
                codes[code + offset] = label
            rows.append(f'{{.name = "{name}", .codepoint = 0x{code:X}, .colour = 0x{colour[1:]}, '
                        f'.accented = {"true" if second else "false"}}},')
    builder = FontBuilder(EM, isTTF=True)
    builder.setupGlyphOrder(list(glyphs))
    builder.setupCharacterMap(codes)
    builder.setupGlyf(glyphs)
    table = builder.font["glyf"]
    builder.setupHorizontalMetrics({name: (width, getattr(table[name], "xMin", 0) or 0) for name, (width, _) in widths.items()})
    builder.setupHorizontalHeader(ascent=ASCENT, descent=DESCENT)
    builder.setupNameTable({"familyName": "Button Prompts", "styleName": "Regular", "designer": "Kenney (www.kenney.nl), Zacksly",
                            "licenseDescription": "Kenney's pictures CC0 1.0, Zacksly's CC BY 3.0"})
    builder.setupOS2(sTypoAscender=ASCENT, sTypoDescender=DESCENT, usWinAscent=ASCENT, usWinDescent=-DESCENT)
    builder.setupPost()
    builder.font["head"].created = builder.font["head"].modified = 0
    builder.font.recalcTimestamp = False
    builder.save(FONT)
    for set_name, file in LICENCES.items():
        shutil.copyfile(SETS / set_name / "LICENSE.txt", RML / file)
    TABLE.write_text("// Written by tools/prompt_font.py from port-assets' sets.\n" + "\n".join(rows) + "\n")
    print(f"{len(rows)} pictures, {len(codes)} glyphs, {FONT.stat().st_size} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
