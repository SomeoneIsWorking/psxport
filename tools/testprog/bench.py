"""Benchmark psxport on the test program (docs/testprog.md, plan 0221): no game data, no driving.

    uv run --frozen python tools/testprog/bench.py build base --ref origin/main
    uv run --frozen python tools/testprog/bench.py build work
    uv run --frozen python tools/testprog/bench.py run base work
    uv run --frozen python tools/testprog/bench.py check work

`build <label> [--ref REF]` builds psxtest_port into build/bench/<label>: from the working tree, or with --ref
from that revision (the tree must be clean; it is checked out for the build and put back after).

`run <a> <b>` runs each label's binary --runs times on --scene for --frames logic frames, hidden, silent and
unpaced at the player's settings (ires 0, fps60, a 3840x2160 sink) with the perf meter on, shooting the presents
--shots names. It prints the per-phase CPU instructions and per-present GPU work of both against their run-to-run
spread (tools/perf_compare.py), and whether every run's pictures equal the first run of <a>. Logs and shots go to
scratch/bench/<label>/run<k>/.

`check <label>` runs each checked scene (CHECKED, or each --scene) with the control channel on, steps it paused until
the guest's frame counter reads --frames, and prints the test program's `vramcheck` reply: how many of the pixels the
scene drew differ, as the guest read them back through GPUREAD, from what its words draw. `state` saves the machine at
--frames, shoots the presents 20 and 21 frames on, runs 200 frames past the save, loads it, shoots the same frames
again and says whether each pair is byte-identical. Logs, states and shots go to scratch/bench/<label>/.
"""
from __future__ import annotations

import argparse
import http.client
import os
import subprocess
import sys
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/port"))
from launch_environment import agent_environment  # noqa: E402
from perf_compare import compare  # noqa: E402


def git(*args: str) -> str:
    return subprocess.run(["git", "-C", str(ROOT), *args], check=True, capture_output=True, text=True).stdout.strip()


def build_tree(label: str) -> None:
    env = dict(os.environ, CC=os.environ.get("CC", "clang"), CXX=os.environ.get("CXX", "clang++"))
    subprocess.run([sys.executable, str(ROOT / "tools/build.py"), "--build", str(ROOT / "build/bench" / label)],
                   cwd=ROOT, env=env, check=True)


def build(label: str, ref: str | None) -> None:
    if ref is None:
        build_tree(label)
        return
    if git("status", "--porcelain", "--untracked-files=no"):
        raise SystemExit("the psxport tree is dirty; commit or stash before building another revision")
    start = git("rev-parse", "--abbrev-ref", "HEAD")
    if start == "HEAD":
        start = git("rev-parse", "HEAD")
    git("checkout", "-q", "--detach", ref)
    try:
        build_tree(label)
    finally:
        git("checkout", "-q", start)


def run_once(label: str, k: int, args: argparse.Namespace) -> Path:
    binary = ROOT / "build/bench" / label / "bin/psxtest_port"
    if not binary.exists():
        raise SystemExit(f"{binary} is missing: run `bench.py build {label}` first")
    out = ROOT / "scratch/bench" / label / f"run{k}"
    shots = ROOT / "scratch/screenshots"
    out.mkdir(parents=True, exist_ok=True)
    for old in list(out.glob("present_*.png")) + (list(shots.glob("present_*.png")) if shots.is_dir() else []):
        old.unlink()
    settings = out / "settings.ini"
    settings.write_text("ires=0\nfps60=1\n")
    env = agent_environment(dict(os.environ, PSXPORT_PRESENT_SINK="3840x2160", PSXPORT_DEBUG="perf",
                                 PSXPORT_NATIVE_FRAMES=str(args.frames), PSXPORT_TESTPROG_SCENE=args.scene,
                                 PSXPORT_PRESENT_SHOT_AT=args.shots), settings)
    log = out / "run.log"
    with log.open("w") as sink:
        code = subprocess.call([str(binary)], cwd=ROOT, env=env, stdout=sink, stderr=subprocess.STDOUT)
    if code != 0:
        raise SystemExit(f"{label} run {k} exited {code}; see {log}")
    for shot in shots.glob("present_*.png") if shots.is_dir() else []:
        shot.rename(out / shot.name)
    return out


CHECKED = ("feedback", "copy-drawn", "clut-drawn", "read-drawn", "mask", "semi", "upload-mid", "state")
# testprog.c's facts table: its address and the index of the frame counter's address in it.
FACTS = 0x8001000C
FACTS_FRAME_COUNTER = 6


class Channel:
    """The product's control channel on `port`."""

    def __init__(self, port: int) -> None:
        self.url = f"http://127.0.0.1:{port}/command"

    def ask(self, line: str) -> str:
        request = urllib.request.Request(self.url, data=line.encode())
        return urllib.request.urlopen(request, timeout=120).read().decode().strip()

    def wait_ready(self, proc: subprocess.Popen) -> None:
        for _ in range(300):
            if proc.poll() is not None:
                raise SystemExit(f"the product exited {proc.returncode} before its control channel answered")
            try:
                self.ask("help")
                return
            except OSError:
                time.sleep(0.2)
        raise SystemExit("the control channel never answered")

    def word(self, address: int) -> int:
        return int(self.ask(f"rw {address:08X} 1").split()[1], 16)

    def frame(self) -> int:
        return self.word(self.word(FACTS + 4 * FACTS_FRAME_COUNTER))

    def run_to(self, target: int) -> None:
        """Paused, step until the guest's frame counter reads `target`; `step` returns before its frames run."""
        now = self.frame()
        if now > target:
            raise SystemExit(f"frame {now} is already past {target}")
        if now < target:
            self.ask(f"step {target - now}")
        for _ in range(6000):
            now = self.frame()
            if now >= target:
                break
            time.sleep(0.02)
        if now != target:
            raise SystemExit(f"stepped to frame {now}, not {target}")


def check_state(channel: Channel, out: Path, frames: int) -> str:
    """Save at `frames`, shoot two presents 20 frames on, run past a full cycle of cells, load, and shoot the same
    two frames again: each must equal its unbroken shot."""
    saved = frames
    shown = (saved + 20, saved + 21)
    state = out / "check-state.state"
    channel.run_to(saved)
    channel.ask(f"state save {state}")
    for frame in shown:
        channel.run_to(frame)
        channel.ask(f"pshot {out / f'state-unbroken-{frame}.png'}")
    channel.run_to(saved + 200)
    reply = channel.ask(f"state load {state}")
    if "REFUSED" in reply:
        return reply
    for frame in shown:
        channel.run_to(frame)
        channel.ask(f"pshot {out / f'state-loaded-{frame}.png'}")
    differ = [f for f in shown
              if (out / f"state-unbroken-{f}.png").read_bytes() != (out / f"state-loaded-{f}.png").read_bytes()]
    presents = "presents after load equal unbroken" if not differ else f"presents DIFFER at frames {differ}"
    return f"{channel.ask('vramcheck')}; {presents}"


def check(label: str, frames: int, port: int, scenes: list[str]) -> None:
    binary = ROOT / "build/bench" / label / "bin/psxtest_port"
    out = ROOT / "scratch/bench" / label
    out.mkdir(parents=True, exist_ok=True)
    settings = out / "check-settings.ini"
    settings.write_text("ires=0\nfps60=1\n")
    for scene in scenes:
        env = agent_environment(dict(os.environ, PSXPORT_PRESENT_SINK="3840x2160", PSXPORT_TESTPROG_SCENE=scene,
                                     PSXPORT_DEBUG_SERVER=str(port)), settings)
        log = out / f"check-{scene}.log"
        with log.open("w") as sink:
            proc = subprocess.Popen([str(binary)], cwd=ROOT, env=env, stdout=sink, stderr=subprocess.STDOUT)
            try:
                channel = Channel(port)
                channel.wait_ready(proc)
                channel.ask("pause")
                if scene == "state":
                    print(check_state(channel, out, frames))
                else:
                    channel.run_to(frames)
                    print(channel.ask("vramcheck"))
                channel.ask("quit")
                proc.wait(timeout=60)
            except (OSError, http.client.HTTPException):
                print(f"{scene}: the product ended with status {proc.wait(timeout=60)} mid-check; see {log}")
            finally:
                if proc.poll() is None:
                    proc.kill()


def run(args: argparse.Namespace) -> None:
    dirs = {label: [run_once(label, k, args) for k in range(args.runs)] for label in (args.a, args.b)}
    compare([d / "run.log" for d in dirs[args.a]], [d / "run.log" for d in dirs[args.b]])
    reference = dirs[args.a][0]
    names = sorted(p.name for p in reference.glob("present_*.png"))
    if not names:
        print("pictures: none shot")
        return
    for label, runs in dirs.items():
        for k, d in enumerate(runs):
            differ = [n for n in names if not (d / n).exists() or (d / n).read_bytes() != (reference / n).read_bytes()]
            print(f"pictures {label} run{k}: {'same' if not differ else 'DIFF ' + ' '.join(differ)}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    b = sub.add_parser("build", help="build psxtest_port into build/bench/<label>")
    b.add_argument("label")
    b.add_argument("--ref", help="a revision to build instead of the working tree")
    r = sub.add_parser("run", help="run two labels' binaries and compare them")
    r.add_argument("a")
    r.add_argument("b")
    r.add_argument("--scene", default="bench-field", help="a test program scene (default bench-field)")
    r.add_argument("--frames", type=int, default=600, help="logic frames per run (default 600)")
    r.add_argument("--runs", type=int, default=2, help="runs per label (default 2)")
    r.add_argument("--shots", default="300,301", help="presents to shoot (default 300,301)")
    c = sub.add_parser("check", help="run each checked scene and print vramcheck")
    c.add_argument("label")
    c.add_argument("--frames", type=int, default=30, help="frames to step before checking (default 30)")
    c.add_argument("--port", type=int, default=7431, help="control channel port (default 7431)")
    c.add_argument("--scene", action="append", choices=CHECKED, help="check only this scene (repeatable)")
    args = parser.parse_args()
    if args.command == "check":
        check(args.label, args.frames, args.port, args.scene or list(CHECKED))
    elif args.command == "build":
        build(args.label, args.ref)
    else:
        run(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
