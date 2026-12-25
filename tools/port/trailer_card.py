"""The end card of a trailer, over scenery of the game: landscape and portrait films for re-harness ``tools/trailer_cut.py``.

    uv run --frozen python tools/port/trailer_card.py CARD.json OUT

CARD.json: {"scenes": [film, ...], "from": frame, "seconds": s, "font": file, "title": [line, ...], "colour", "edge",
            "lines": [line, ...]}
The scenes stand side by side, one above the other in the portrait card, under a darkened middle with the title and the
lines. OUT gets card-landscape.mov and card-portrait.mov. ``from`` skips frames of the scenes, and ``"slow": 2`` plays them at half
speed when they are shorter than the card. Plan 0294.
"""

import json
import subprocess
import sys
from pathlib import Path

FPS = 60
SHAPES = {"landscape": (1920, 1080), "portrait": (1080, 1920)}
BAR = 1.14  # the film's picture without the bars above and below


def lettering(spec: dict, size: tuple[int, int], out: Path) -> None:
    """The words as one transparent picture: the title with a dark edge, the lines below it."""
    width, height = size
    tall = height > width
    widest = max(int(subprocess.run(["magick", "-font", spec["font"], "-pointsize", "100", f"label:{line}", "-format", "%w", "info:"],
                                    check=True, capture_output=True, text=True).stdout) for line in spec["title"])
    points = min(150 if tall else 170, int(100 * width * 0.88 / widest))
    small = min(48, int(width * 0.88 / (0.61 * max(len(line) for line in spec["lines"]))))
    font = ["-font", spec["font"]]
    gap = int(points * 1.05)
    block = gap * len(spec["title"]) + 50 + int(small * 1.6) * len(spec["lines"])
    top = (height - block) // 2
    command = ["magick", "-size", f"{width}x{height}", "xc:none",
               "-fill", "#000000a8", "-draw", f"rectangle -100,{top - 40} {width + 100},{top + block + 40}", "-channel", "A", "-blur", "0x40", "+channel",
               *font, "-gravity", "north"]
    for i, line in enumerate(spec["title"]):
        at = f"+0+{top + i * gap}"
        command += ["-pointsize", str(points), "-fill", spec["edge"], "-stroke", spec["edge"], "-strokewidth", "14", "-annotate", at, line,
                    "-fill", spec["colour"], "-stroke", "none", "-annotate", at, line]
    for i, line in enumerate(spec["lines"]):
        command += ["-pointsize", str(small), "-fill", "white", "-stroke", "none",
                    "-annotate", f"+0+{top + gap * len(spec['title']) + 50 + i * int(small * 1.6)}", line]
    subprocess.run([*command, str(out)], check=True)


def card(spec: dict, shape: str, out: Path) -> Path:
    width, height = SHAPES[shape]
    scenes = spec["scenes"]
    tall = shape == "portrait"
    part = (width, height // len(scenes)) if tall else (width // len(scenes), height)
    words = out / f"card-{shape}.png"
    lettering(spec, (width, height), words)
    chain = "".join(
        f"[{i}:v]setpts={spec.get('slow', 1)}*PTS,fps={FPS},crop=iw/{BAR}:ih/{BAR},scale={part[0]}:{part[1]}:force_original_aspect_ratio=increase:flags=lanczos,"
        f"crop={part[0]}:{part[1]},setsar=1[s{i}];" for i in range(len(scenes)))
    joined = "".join(f"[s{i}]" for i in range(len(scenes)))
    chain += f"{joined}{'vstack' if tall else 'hstack'}=inputs={len(scenes)}[all];" if len(scenes) > 1 else "[s0]null[all];"
    chain += f"movie={words}:loop=0,setpts=N/({FPS}*TB),fade=t=in:st=0.25:d=0.4:alpha=1[words];[all][words]overlay=shortest=1[v]"
    inputs = [arg for scene in scenes for arg in ("-ss", f"{spec.get('from', 0) / FPS:.6f}", "-i", scene)]
    film = out / f"card-{shape}.mov"
    subprocess.run(["ffmpeg", "-loglevel", "error", "-y", *inputs, "-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo", "-filter_complex", chain,
                    "-map", "[v]", "-map", f"{len(scenes)}:a", "-frames:v", str(round(spec["seconds"] * FPS)), "-t", str(spec["seconds"]),
                    "-c:v", "libx264", "-threads", "3", "-crf", "8", "-pix_fmt", "yuv420p", "-c:a", "pcm_s16le", str(film)], check=True)
    return film


def main() -> None:
    spec, out = json.loads(Path(sys.argv[1]).read_text()), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    for shape in SHAPES:
        print(card(spec, shape, out))


if __name__ == "__main__":
    main()
