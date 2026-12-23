"""Publish a title's GitHub release from this machine: the AppImage and the Windows archive are built here, the
macOS apps by the hosted workflow, on an Apple-silicon and an Intel Mac.

    P=external/psxport/tools/port/publish_release.py
    uv run --frozen python $P build --product <product> --tag vX.Y.Z
    uv run --frozen python $P publish --tag vX.Y.Z --changes <notes.md>

Run from a clean title root whose HEAD is on ``origin``. ``build`` leaves both packages in ``build/release``, to be
played there first. ``publish`` takes those very files: it refuses when one changed or when the title or the
framework moved on since. It pushes the tag at HEAD, creates the release and dispatches the title's ``release.yml``
with ``platforms=macos`` to add the app.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import psxport_fetch
from port.appimage_container import Refused, origin_repository

PORT_TOOLS = Path(__file__).resolve().parent
RELEASE_DIR = Path("build") / "release"
RECORD = "packages.json"  # what `build` made, and from which commits
NOTES = ("Bring your own disc: the first-run screen asks for it.\n\n"
         "The macOS files are added a while after the others. The game starts on an Apple silicon Mac, but has not been "
         "played there.")


def run(command: Sequence[str], cwd: Path) -> str:
    print(f"[publish] {' '.join(command)}", flush=True)
    completed = subprocess.run(list(command), cwd=cwd, text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise Refused(f"{command[0]} {command[1] if len(command) > 1 else ''} failed:\n"
                      f"{(completed.stdout + completed.stderr).strip()[-4000:]}")
    return completed.stdout


def tool(name: str, *arguments: str) -> list[str]:
    return ["uv", "run", "--frozen", "python", str(PORT_TOOLS / name), *arguments]


def require_published_head(root: Path, tag: str) -> None:
    if run(["git", "status", "--porcelain"], root).strip():
        raise Refused("the title tree is dirty; a release is built from a clean commit")
    run(["git", "fetch", "--quiet", "origin"], root)
    head = run(["git", "rev-parse", "HEAD"], root).strip()
    if run(["git", "branch", "-r", "--contains", head], root).strip() == "":
        raise Refused("HEAD is not on origin; push it first")
    if run(["git", "ls-remote", "--tags", "origin", f"refs/tags/{tag}"], root).strip():
        raise Refused(f"origin already has {tag}")


def sources(root: Path) -> dict[str, str]:
    return {"title": run(["git", "rev-parse", "HEAD"], root).strip(),
            "framework": run(["git", "rev-parse", "HEAD"], PORT_TOOLS).strip()}


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(root: Path, product: str, tag: str) -> None:
    release = root / RELEASE_DIR
    for stale in release.glob("*"):
        if stale.is_file():
            stale.unlink()
    if run(["git", "status", "--porcelain"], PORT_TOOLS).strip():
        raise Refused("the framework tree is dirty; a release is built from a clean commit")
    # The container has no use for the network or git, so the title's maps are fetched here.
    if unfetched := psxport_fetch.init_title_maps(str(root)):
        raise Refused(f"could not fetch {', '.join(unfetched)}")
    built_from = sources(root)
    run(tool("appimage_container.py", "--product", product, "--version", tag), root)
    run(tool("consumer_build.py", "--platform", "windows", "--target", product), root)
    run(tool("windows_package.py", "--binary", f"build/windows/bin/{product}.exe", "--version", tag,
             "--output", str(RELEASE_DIR)), root)
    packages = sorted(path for path in release.iterdir()
                      if path.name.endswith((".AppImage", ".AppImage.zsync", "-windows-x86_64.zip")))
    for ending in (".AppImage", ".zip"):
        if not any(path.name.endswith(ending) for path in packages):
            raise Refused(f"{release} lacks its {ending}: {[path.name for path in packages]}")
    record = {"tag": tag, **built_from, "files": {path.name: digest(path) for path in packages}}
    (release / RECORD).write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    print(f"[publish] built, now play them: {', '.join(str(path) for path in packages)}", flush=True)


def publish(root: Path, tag: str, changes: Path | None) -> None:
    release = root / RELEASE_DIR
    if not (release / RECORD).is_file():
        raise Refused(f"{release} holds no built packages; run `build` first")
    record = json.loads((release / RECORD).read_text(encoding="utf-8"))
    if record["tag"] != tag:
        raise Refused(f"the built packages are {record['tag']}, not {tag}")
    for name, commit in sources(root).items():
        if record[name] != commit:
            raise Refused(f"the packages were built from {name} {record[name][:10]}, which is now at {commit[:10]}")
    for name, expected in record["files"].items():
        if not (release / name).is_file() or digest(release / name) != expected:
            raise Refused(f"{name} is not the file `build` made")
    notes = f"{changes.read_text(encoding='utf-8').strip()}\n\n{NOTES}" if changes else NOTES
    repository = origin_repository(root)
    run(["git", "tag", tag], root)
    run(["git", "push", "--quiet", "origin", f"refs/tags/{tag}"], root)
    run(["gh", "release", "create", tag, "--repo", repository, "--verify-tag", "--title", tag,
         "--notes", notes, *(str(release / name) for name in record["files"])], root)
    run(["gh", "workflow", "run", "release.yml", "--repo", repository, "--ref", "main",
         "-f", f"tag={tag}", "-f", "platforms=macos"], root)
    print(f"[publish] {repository} {tag}: {len(record['files'])} files here, macOS dispatched", flush=True)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    steps = parser.add_subparsers(dest="step", required=True)
    building = steps.add_parser("build", help="build both packages into build/release")
    building.add_argument("--product", required=True, help="the title's port target, e.g. tomba2_port")
    publishing = steps.add_parser("publish", help="release the packages `build` made")
    publishing.add_argument("--changes", type=Path, help="a Markdown file: what a player notices in this release")
    for step in (building, publishing):
        step.add_argument("--tag", required=True, help="the release tag, vX.Y.Z")
    args = parser.parse_args(argv)
    root = Path.cwd().resolve()
    try:
        if not re.fullmatch(r"v\d+\.\d+\.\d+", args.tag):
            raise Refused(f"--tag {args.tag!r} is not vX.Y.Z")
        require_published_head(root, args.tag)
        if args.step == "build":
            build(root, args.product, args.tag)
        else:
            publish(root, args.tag, args.changes)
    except Refused as error:
        print(f"REFUSED: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
