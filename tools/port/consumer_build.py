#!/usr/bin/env python3
"""Configure and build a title repository against this psxport checkout with Ninja.

    CC=clang CXX=clang++ uv run --frozen python external/psxport/tools/port/consumer_build.py \\
        [--build build/agent|build/ci|build/<name>] [--platform host|windows|macos|android] [--target NAME]... [-DNAME=VALUE]...
        [--release-version vX.Y.Z]

Run from the title root. The configure is the launcher's (`launcher.configure_consumer`), so the
compiler choice is the player's, at RelWithDebInfo. `--platform windows`
cross-compiles with llvm-mingw into `build/windows`; `--platform macos` builds the Mac's own architecture into
`build/macos`, both against the pinned target libraries (`port/release_platform.py`). `host` links the host's
own pins (`release_platform.pinned`) in the host tree. `-DPSXPORT_DIR=<checkout>`
builds against another framework tree (an exported commit) with the same pins; never configure a title by hand.
`--release-version` is a release package's build: of a title that declares updates it holds the updater
(`product_updates.py`), which no other build does.
"""

from __future__ import annotations

import argparse
import os
import sys
from collections.abc import Sequence
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from automation.process import ToolError
from port import app_icon, desktop_shortcut, product_updates, release_platform
from port.launcher import (
    AGENT_BUILD,
    PLATFORM_BUILDS,
    build_targets,
    configure_consumer,
    maintainer_build,
)


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--build", type=Path, help=f"default {AGENT_BUILD}, or the platform's own build tree")
    parser.add_argument("--platform", choices=("host", *release_platform.PLATFORMS), default="host")
    parser.add_argument("--target", action="append", default=[])
    parser.add_argument("--jobs", type=int, help="compile jobs (default: one per usable core)")
    parser.add_argument("-D", dest="definitions", action="append", default=[], metavar="NAME=VALUE")
    parser.add_argument("--release-version", metavar="vX.Y.Z", help="the release this build is packaged for")
    parser.add_argument("--update-trial-key", metavar="KEY",
                        help="the only public key the updater takes, for update_check.py; never for a release")
    args = parser.parse_args(argv)
    root = Path.cwd().resolve()
    try:
        environment = dict(os.environ)
        definitions = [f"-D{item}" for item in args.definitions]
        definitions += product_updates.definitions(root, args.platform, args.release_version, args.update_trial_key)
        build = maintainer_build(root, args.build or PLATFORM_BUILDS.get(args.platform, AGENT_BUILD))
        if args.platform == "windows":
            icon = app_icon.ico(desktop_shortcut.resolve(root).icon, build / "icon" / "app.ico", build / "icon")
            definitions.append(f"-DPSXPORT_PRODUCT_ICON={icon}")
        configure_consumer(root, build, "RelWithDebInfo", definitions, environment, platform=args.platform)
        build_targets(build, args.target, environment, args.jobs)
    except (ToolError, product_updates.Refused) as error:
        print(f"[build] FAILED: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
