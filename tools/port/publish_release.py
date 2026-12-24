"""Publish a title's GitHub release from this machine: the AppImage and the Windows archive are built here, the
macOS apps by the hosted workflow, on an Apple-silicon and an Intel Mac.

    P=external/psxport/tools/port/publish_release.py
    uv run --frozen python $P build --product <product> --tag vX.Y.Z
    uv run --frozen python $P publish --tag vX.Y.Z --changes <notes.md>
    uv run --frozen python $P update-previous --product <product> --tag vX.Y.Z    # a title with updates

Run from a clean title root whose HEAD is on ``origin``. ``build`` leaves both packages in ``build/release``, to be
played there first. ``publish`` takes those very files: it refuses when one changed or when the title or the
framework moved on since. It pushes the tag at HEAD, creates the release and dispatches the title's ``release.yml``
with ``platforms=macos`` to add the app.

A title with updates (``product_updates.py``) is built under self-update's ``release_signing.py build``, which notes
what the packages were built from. ``publish`` signs them before anything leaves this machine, and publishes the draft
only when GitHub holds the signed files. ``update-previous`` then lets the release before update itself to this one.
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
from port import product_updates, update_check
from port.product_updates import origin_repository
from port.release_package import PACKAGE_ENDINGS, Mismatch, Refused, Title, package_name, resolve_title

PORT_TOOLS = Path(__file__).resolve().parent
RELEASE_DIR = Path("build") / "release"
RECORD = "packages.json"  # what `build` made, and from which commits
SIGNED_LIST = ("self-update.json", "self-update.json.minisig")
NOTES = ("Bring your own disc: the first-run screen asks for it.\n\n"
         "The macOS files are added a while after the others. The README says how much of "
         "the game has been played on a Mac.")


def run(command: Sequence[str], cwd: Path) -> str:
    print(f"[publish] {' '.join(command)}", flush=True)
    completed = subprocess.run(list(command), cwd=cwd, text=True, capture_output=True, check=False)
    if completed.returncode != 0:
        raise Refused(f"{command[0]} {command[1] if len(command) > 1 else ''} failed:\n"
                      f"{(completed.stdout + completed.stderr).strip()[-4000:]}")
    return completed.stdout


def tool(name: str, *arguments: str) -> list[str]:
    return ["uv", "run", "--frozen", "python", str(PORT_TOOLS / name), *arguments]


def signing(*arguments: str) -> list[str]:
    if not product_updates.SIGNING.is_file():
        raise Refused(f"{product_updates.SIGNING} is missing; run `git submodule update --init` in the framework")
    return [sys.executable, str(product_updates.SIGNING), *arguments]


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


def package(root: Path, product: str, tag: str) -> None:
    """The packages of this machine's two platforms, into the release folder."""
    run(tool("appimage_container.py", "--product", product, "--version", tag), root)
    run(tool("consumer_build.py", "--platform", "windows", "--target", product, "--release-version", tag), root)
    run(tool("windows_package.py", "--binary", f"build/windows/bin/{product}.exe", "--version", tag,
             "--output", str(RELEASE_DIR)), root)


def build(root: Path, title: Title, product: str, tag: str) -> None:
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
    names = {platform: package_name(title, tag, platform) for platform in PACKAGE_ENDINGS}
    if title.updates:
        outputs = [argument for name in names.values() for argument in ("--output", str(RELEASE_DIR / name))]
        run(signing("build", "--tree", str(root), *outputs, "--",
                    *tool("publish_release.py", "package", "--product", product, "--tag", tag)), root)
    else:
        package(root, product, tag)
    for name in names.values():
        if not (release / name).is_file():
            raise Refused(f"{release} lacks {name}")
        if title.updates:
            product_updates.audit(title, tag, release / name)
    packages = sorted(path for path in release.iterdir() if path.is_file())
    record = {"tag": tag, **built_from, "files": {path.name: digest(path) for path in packages}}
    (release / RECORD).write_text(json.dumps(record, indent=2) + "\n", encoding="utf-8")
    print(f"[publish] built, now play them: {', '.join(str(path) for path in packages)}", flush=True)


def sign(root: Path, title: Title, repository: str, tag: str) -> list[Path]:
    """The signed list of this machine's packages, made before anything is uploaded."""
    release = root / RELEASE_DIR
    packages = [argument for platform in PACKAGE_ENDINGS
                for argument in ("--built-here", f"{platform}={package_name(title, tag, platform)}")]
    commit = run(["git", "rev-parse", "HEAD"], root).strip()
    run(signing("sign", str(release), "--repository", repository, "--product", title.name,
                "--version", product_updates.number(tag), "--commit", commit, "--checkout", str(root), *packages), root)
    return [release / name for name in SIGNED_LIST]


def publish(root: Path, title: Title, tag: str, changes: Path | None) -> None:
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
    files = [release / name for name in record["files"]]
    run(["git", "tag", tag], root)
    if title.updates:
        try:
            files += sign(root, title, repository, tag)
        except Refused:
            run(["git", "tag", "--delete", tag], root)  # nothing was published under it
            raise
    run(["git", "push", "--quiet", "origin", f"refs/tags/{tag}"], root)
    run(["gh", "release", "create", tag, "--repo", repository, "--verify-tag", "--title", tag, "--notes", notes,
         *(["--draft"] if title.updates else []), *(str(path) for path in files)], root)
    if title.updates:
        run(signing("compare", str(release), "--repository", repository, "--version", product_updates.number(tag)),
            root)
        run(["gh", "release", "edit", tag, "--repo", repository, "--draft=false"], root)
    run(["gh", "workflow", "run", "release.yml", "--repo", repository, "--ref", "main",
         "-f", f"tag={tag}", "-f", "platforms=macos"], root)
    print(f"[publish] {repository} {tag}: {len(files)} files here, macOS dispatched", flush=True)


def update_previous(root: Path, title: Title, product: str, tag: str) -> None:
    """Players' copies of the release before this one update themselves to it, from the public page."""
    if not title.updates:
        raise Refused(f"{title.name} has no updates")
    repository = origin_repository(root)
    listed = json.loads(run(["gh", "release", "list", "--repo", repository, "--json", "tagName,isDraft"], root))
    public = [release["tagName"] for release in listed if not release["isDraft"]]
    if public[:1] != [tag]:
        raise Refused(f"the newest public release is {public[0] if public else 'none'}, not {tag}")
    if len(public) < 2:
        print("[publish] this is the first release, so none updates to it", flush=True)
        return
    folder = root / "build" / "update-check" / "previous" / public[1]
    folder.mkdir(parents=True, exist_ok=True)
    run(["gh", "release", "download", public[1], "--repo", repository, "--dir", str(folder), "--clobber"], root)
    if not (folder / SIGNED_LIST[0]).is_file():
        print(f"[publish] {public[1]} has no updater, so none is tried", flush=True)
        return
    for system, platform in update_check.PLATFORMS.items():
        old = folder / package_name(title, public[1], platform)
        update_check.check_live(root, title, product, system, old, public[1], tag)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    steps = parser.add_subparsers(dest="step", required=True)
    building = steps.add_parser("build", help="build both packages into build/release")
    packaging = steps.add_parser("package", help="`build`'s own step; it makes the packages and checks nothing")
    publishing = steps.add_parser("publish", help="release the packages `build` made")
    publishing.add_argument("--changes", type=Path, help="a Markdown file: what a player notices in this release")
    updating = steps.add_parser("update-previous", help="try the update from the release before to this public one")
    for step in (building, packaging, updating):
        step.add_argument("--product", required=True, help="the title's port target, e.g. tomba2_port")
    for step in (building, packaging, publishing, updating):
        step.add_argument("--tag", required=True, help="the release tag, vX.Y.Z")
    args = parser.parse_args(argv)
    root = Path.cwd().resolve()
    try:
        if not re.fullmatch(r"v\d+\.\d+\.\d+", args.tag):
            raise Refused(f"--tag {args.tag!r} is not vX.Y.Z")
        title = resolve_title(root)
        if args.step == "package":
            package(root, args.product, args.tag)
        elif args.step == "update-previous":
            update_previous(root, title, args.product, args.tag)
        else:
            require_published_head(root, args.tag)
            if args.step == "build":
                build(root, title, args.product, args.tag)
            else:
                publish(root, title, args.tag, args.changes)
    except (Refused, Mismatch) as error:
        print(f"REFUSED: {error}", file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
