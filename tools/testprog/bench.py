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

`check <label>` runs each checked scene (CHECKED) for --frames frames with the control channel on and prints the
test program's `vramcheck` reply: how many of the scene's off-screen pixels, as VRAM readers see them, differ from
gpu.c's. Logs go to scratch/bench/<label>/check-<scene>.log.
"""
from __future__ import annotations

import argparse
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


CHECKED = ("feedback", "copy-drawn", "clut-drawn")


def check(label: str, frames: int, port: int) -> None:
    binary = ROOT / "build/bench" / label / "bin/psxtest_port"
    out = ROOT / "scratch/bench" / label
    out.mkdir(parents=True, exist_ok=True)
    settings = out / "check-settings.ini"
    settings.write_text("ires=0\nfps60=1\n")
    for scene in CHECKED:
        env = agent_environment(dict(os.environ, PSXPORT_PRESENT_SINK="3840x2160", PSXPORT_TESTPROG_SCENE=scene,
                                     PSXPORT_DEBUG_SERVER=str(port)), settings)
        log = out / f"check-{scene}.log"
        with log.open("w") as sink:
            proc = subprocess.Popen([str(binary)], cwd=ROOT, env=env, stdout=sink, stderr=subprocess.STDOUT)
            try:
                url = f"http://127.0.0.1:{port}/command"
                ask = lambda line: urllib.request.urlopen(urllib.request.Request(url, data=line.encode()),
                                                          timeout=120).read().decode().strip()
                for _ in range(300):
                    try:
                        ask("help")
                        break
                    except OSError:
                        time.sleep(0.2)
                ask("pause")
                ask(f"step {frames}")
                print(ask("vramcheck"))
                ask("quit")
                proc.wait(timeout=60)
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
    args = parser.parse_args()
    if args.command == "check":
        check(args.label, args.frames, args.port)
    elif args.command == "build":
        build(args.label, args.ref)
    else:
        run(args)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
