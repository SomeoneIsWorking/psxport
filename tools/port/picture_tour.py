"""Goes through a title's warp places and lists the faults its own pictures showed (plan 0333).

    picture_tour.py <product> <disc> <out folder> [--places 1/0,2/3] [--skip N] [--minutes 8] [--port 5990]

At each place the game runs unpaced and hidden while the player walks and the camera turns both ways. `tour.txt` gets the
place's warnings, `faults.txt` them all, summed by fault and guest function, and a place with a warning leaves its picture.
A tour that ran out of minutes says the `--skip` that goes on from there.
"""

from __future__ import annotations

import argparse
import re
import time
from collections import defaultdict
from pathlib import Path

from film import Film

WARNING = re.compile(r"^(?P<fault>[^:]+): (?P<writer>0x[0-9A-F]{8}) on .*?: (?P<polygons>\d+) polygons in (?P<frames>\d+) frames, "
                     r"(?P<area>\d+) px a frame")
SETTLE = 420  # pictures from a taken warp to the first look: the load and the opening scene
LEG = 110  # pictures of each turn


def arrivals(tree: str) -> list[str]:
    """The paths of a `warp ?` listing that hold no further places."""
    paths: list[tuple[int, str]] = []
    leaves: list[str] = []
    rows = [line for line in tree.splitlines() if re.match(r"\s+\d+ ", line)]
    for number, row in enumerate(rows):
        depth = (len(row) - len(row.lstrip())) // 2
        while paths and paths[-1][0] >= depth:
            paths.pop()
        path = "/".join([*(part for _, part in paths), row.split()[0]])
        following = rows[number + 1] if number + 1 < len(rows) else ""
        if (len(following) - len(following.lstrip())) // 2 <= depth:
            leaves.append(path)
        paths.append((depth, row.split()[0]))
    return leaves


def places(film: Film, limit: float = 90) -> list[str]:
    end = time.monotonic() + limit
    while time.monotonic() < end:
        listed = arrivals(film.send("warp ?"))
        if listed:
            return listed
        press_on(film)
    raise RuntimeError("the title lists no warp places")


def press_on(film: Film) -> None:
    film.send("tap start 4")
    time.sleep(0.8)
    film.send("tap x 4")
    time.sleep(0.8)


def arrive(film: Film, place: str, limit: float = 90) -> str:
    end = time.monotonic() + limit
    while (reply := film.send(f"warp {place}")).startswith("refused") and time.monotonic() < end:
        if "empty on the disc" in reply:
            break
        press_on(film)
    return reply


def axis(film: Film, name: str, value: float) -> None:
    film.send(f"gamepad axis {name} {int(value * 32767)}")


def look(film: Film) -> list[str]:
    film.wait(SETTLE)
    film.send("warnings clear")
    for turn in (0.7, -0.7):
        axis(film, "lefty", -1)
        axis(film, "rightx", turn)
        film.wait(LEG)
    for name in ("lefty", "rightx"):
        axis(film, name, 0)
    return film.send("warnings 40").splitlines()[1:]


def summarise(path: Path, totals: dict[tuple[str, str], list[int | str]]) -> None:
    order = sorted(totals.items(), key=lambda item: item[1][1], reverse=True)
    path.write_text("".join(f"{fault}: {writer}: {count} place(s), worst {worst} with {pixels} px a frame\n"
                            for (fault, writer), (count, pixels, worst) in order))


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("product", type=Path)
    parser.add_argument("disc")
    parser.add_argument("out", type=Path)
    parser.add_argument("--places", default="")
    parser.add_argument("--skip", type=int, default=0)
    parser.add_argument("--minutes", type=float, default=8)
    parser.add_argument("--port", type=int, default=5990)
    arguments = parser.parse_args()
    end = time.monotonic() + arguments.minutes * 60
    totals: dict[tuple[str, str], list[int | str]] = defaultdict(lambda: [0, 0, ""])
    settings = {"aspect": "1", "fps60": "0", "ires": "4"}
    with Film(arguments.product, arguments.out, disc=arguments.disc, settings=settings, port=arguments.port,
              environment={"PSXPORT_DEBUG": "picture,owners"}) as film, (film.out / "tour.txt").open("a") as tour:
        tour.write(f"== {Path(arguments.disc).name}\n")
        every = arguments.places.split(",") if arguments.places else places(film)
        for number, place in enumerate(every[arguments.skip:], arguments.skip):
            if time.monotonic() > end:
                print(f"out of time: go on with --skip {number} of {len(every)}", file=tour)
                break
            reply = arrive(film, place)
            if reply.startswith("refused"):
                print(f"{place}: {reply[:200]}", file=tour, flush=True)
                continue
            try:
                found = look(film)
            except RuntimeError as error:
                print(f"{place}: {error}", file=tour, flush=True)
                continue
            if found:
                film.shot(place.replace("/", "_"))
            print(f"{place}: {len(found)} warning(s)", *found, sep="\n  ", file=tour, flush=True)
            for line in found:
                if match := WARNING.match(line):
                    total = totals[match["fault"], match["writer"]]
                    pixels = int(match["area"])
                    total[0] += 1
                    if pixels >= total[1]:
                        total[1:] = [pixels, place]
            summarise(film.out / "faults.txt", totals)


if __name__ == "__main__":
    main()
