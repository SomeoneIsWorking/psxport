#!/usr/bin/env python3
"""Has a running game save a bug report now, with its next presents at full size. The game runs on.

    save_report.py [--presents 30] [--pid N]
    ssh ally python3 - --presents 30 < tools/save_report.py      # a game on another machine

Prints the report's folder: screen.png, present_*.png with presents.jsonl, the machine state, settings, pad recording, card, draw
list and log. Every port build with psxport's report endpoint answers (plan 0345); the game needs no option for it. The pictures
stop at 512 MB in memory: 64 presents at 1920x1080, 16 at 3840x2160. Python's standard library only.
"""

import argparse
import os
import socket
import sys
from pathlib import Path


def listening(folder: Path) -> dict[int, Path]:
    """The sockets of games that still run, by process number."""
    found = {}
    for path in folder.glob("report-*.sock"):
        pid = path.stem.removeprefix("report-")
        if pid.isdigit() and Path("/proc", pid).exists():
            found[int(pid)] = path
    return found


def program(pid: int) -> str:
    try:
        return Path("/proc", str(pid), "comm").read_text().strip()
    except OSError:
        return "?"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--presents", type=int, default=30, help="how many pictures from now on, 1 to 120")
    parser.add_argument("--pid", type=int, help="the game's process number, when several run")
    options = parser.parse_args()

    runtime = os.environ.get("XDG_RUNTIME_DIR")
    if not runtime:
        print("XDG_RUNTIME_DIR is not set", file=sys.stderr)
        return 2
    games = listening(Path(runtime) / "psxport")
    if options.pid is not None:
        games = {pid: path for pid, path in games.items() if pid == options.pid}
    if len(games) != 1:
        print("no running game takes a report" if not games else "several games run; choose one with --pid:", file=sys.stderr)
        for pid in sorted(games):
            print(f"  {pid}  {program(pid)}", file=sys.stderr)
        return 2

    with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as game:
        game.settimeout(150)
        game.connect(str(next(iter(games.values()))))
        game.sendall(f"report {options.presents}\n".encode())
        answer = b""
        while chunk := game.recv(4096):
            answer += chunk
    verb, _, rest = answer.decode(errors="replace").strip().partition(" ")
    if verb != "saved":
        print(rest or "the game closed without an answer", file=sys.stderr)
        return 1
    count, _, folder = rest.partition(" ")
    print(f"{count} presents", file=sys.stderr)
    print(folder)
    return 0


if __name__ == "__main__":
    sys.exit(main())
