"""Build a title's release AppImage inside the Ubuntu 22.04 build container.

    uv run --frozen python external/psxport/tools/port/appimage_container.py --product <product>

Run from the title root. The image is the shared one of the pinned ``vendor/ubuntu-build-image``; the
pinned target libraries are built into the title's dependency prefix on first use. The title and the framework checkout are
mounted at their host paths; the build, its uv environment and the dependency prefixes stay under the
title's ``build/``, apart from the host's own trees. The package is audited against glibc 2.35 and carries
GitHub-release update information for the title's ``origin``. Locally this runs under podman; CI passes
``--engine docker``.
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
from collections.abc import Sequence
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from port.launcher import APPIMAGE_BUILD

FRAMEWORK = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(FRAMEWORK / "vendor" / "ubuntu-build-image"))
import ubuntu_build_image  # noqa: E402

# 22.04's libstdc++ 11 has no <format>; libc++ 20 is linked statically, so the package needs no newer GLIBCXX.
CXX_RUNTIME = {"CXXFLAGS": "-stdlib=libc++", "LDFLAGS": "-stdlib=libc++ -static-libstdc++"}
GLIBC_FLOOR = "2.35"
GITHUB_REMOTE = re.compile(r"github\.com[:/]([^/]+/[^/]+?)(?:\.git)?/?$")


class Refused(RuntimeError):
    """The package could not be built."""


def run(command: Sequence[str]) -> None:
    print(f"[appimage-container] {' '.join(command)}", flush=True)
    if subprocess.run(list(command), check=False).returncode != 0:
        raise Refused(f"{command[0]} failed")


def origin_repository(root: Path) -> str:
    completed = subprocess.run(["git", "remote", "get-url", "origin"], cwd=root, text=True,
                               capture_output=True, check=False)
    found = GITHUB_REMOTE.search(completed.stdout.strip()) if completed.returncode == 0 else None
    if found is None:
        raise Refused("the title has no GitHub origin to publish updates from; pass --update-repository")
    return found.group(1)


def in_container(engine: str, tag: str, root: Path, command: Sequence[str]) -> None:
    home = root / "build" / "appimage-home"
    home.mkdir(parents=True, exist_ok=True)
    mounts = [root] + ([FRAMEWORK] if not FRAMEWORK.is_relative_to(root) else [])
    run([engine, "run", "--rm", *ubuntu_build_image.run_options(engine),
         *(argument for mount in mounts for argument in ("-v", f"{mount}:{mount}")),
         "-w", str(root),
         "-e", f"HOME={home}",
         "-e", f"UV_PROJECT_ENVIRONMENT={root / 'build' / 'appimage-venv'}",
         "-e", f"PSXPORT_DEPENDENCY_ROOT={root / 'build' / 'appimage-deps'}",
         *(argument for name, value in CXX_RUNTIME.items() for argument in ("-e", f"{name}={value}")),
         tag, *command])


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--product", required=True, help="the title's port target, e.g. tomba2_port")
    parser.add_argument("--engine", choices=("podman", "docker"), default="podman")
    parser.add_argument("--version", help="release version; defaults to git describe")
    parser.add_argument("--update-repository", metavar="OWNER/REPO", help="defaults to the title's origin")
    parser.add_argument("--allow-dirty", action="store_true",
                        help="developer staging only; a release is built from a clean commit")
    args = parser.parse_args(argv)
    root = Path.cwd().resolve()
    try:
        if shutil.which(args.engine) is None:
            raise Refused(f"{args.engine} is required to build the release AppImage")
        if not re.fullmatch(r"[A-Za-z0-9_]+", args.product):
            raise Refused(f"--product {args.product!r} is not a target name")
        try:
            tag = ubuntu_build_image.ensure(args.engine)
        except ubuntu_build_image.BuildImageError as error:
            raise Refused(str(error)) from error
        build = root / APPIMAGE_BUILD
        consumer = FRAMEWORK / "tools" / "port" / "consumer_build.py"
        packager = FRAMEWORK / "tools" / "port" / "appimage.py"
        in_container(args.engine, tag, root, ["uv", "run", "--frozen", "python", str(consumer),
                                              "--build", str(build), "--target", args.product])
        package = ["uv", "run", "--frozen", "python", str(packager), "--binary", str(build / "bin" / args.product),
                   "--max-glibc", GLIBC_FLOOR, "--output", str(root / "build" / "release"),
                   "--update-repository", args.update_repository or origin_repository(root)]
        if args.version:
            package += ["--version", args.version]
        if args.allow_dirty:
            package.append("--allow-dirty")
        in_container(args.engine, tag, root, package)
        return 0
    except Refused as error:
        print(f"REFUSED: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
