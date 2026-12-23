---
id: 0251
title: ./run.sh starts the game without the Python in between
status: in-progress
created: 2026-12-22
---

# ./run.sh starts the game without the Python in between

Asked for by the build-tooling agent on 2026-12-22, after the user questioned what Tekken 3's Python is for and left the
choice to them (re-harness plan 0011). On Linux, `./run.sh` becomes `cpp-build run`; Tekken 3 first, the others once it
is shown working. Windows and macOS keep `bootstrap.py` until `cpp-build` runs there.

## What the product already does

`selectDiscExecutable` checks everything `tools/provision_executable.py` checks: the size, the SHA-256 and the six
header fields of `titles/tekken3/executable.json`. It finds the disc through the title's key and `PSXPORT_DISC`, in the
environment and then `./.env`, then the first-run choice, then a drop-in; with none it shows the first-run screen.

## What it lacks

1. A disc image as the argument (`./run.sh "/path/to/game.chd"`, in the README). The one argument it takes names an
   executable. A `.chd`, `.cue` or `.bin` argument has to select the disc for this run; a product with several titles
   finds the title whose executable that disc holds.
2. Quotes around a value in `.env`, and `~` in a path: the Python takes both.
3. The default run log, `<state>/psxport/<product>/last-run.log`, which `player_environment` sets. It moves into the
   product, for a shown window that names no `PSXPORT_LOG_FILE`.

## Steps

- [x] The three gaps, in psxport (2026-12-22): shown on Tekken 3 with a disc argument, a wrong and a missing file, a quoted
      `.env` value and a shown run's log; `~` in a path is not taken yet
- [x] Tekken 3 (2026-12-23): `run_environment` in `build.toml`, `run.sh` is `cpp-build run` on Linux,
      `tools/provision_executable.py` gone. Shown: the disc from `.env`, from an argument, a missing file refused, and a
      fresh clone with no psxport beside it, which fetched and built everything. macOS and `PSXPORT_RUN_BUILT` still go
      through `bootstrap.py` and `build/player`, without the provisioning.
- [ ] The other users: `desktop_shortcut.py` (`PSXPORT_RUN_BUILT` becomes `cpp-build run --built`), `remote_install.py`
      (`PSXPORT_LAUNCH_PLAN`)
- [ ] The other titles: each needs a `build.toml` first; only Tekken 3 has one

## Linux packages without the container

`build-tooling` (2026-12-22): `cpp-build build --platform linux-release --profile player`, then
`tools/port/appimage.py --binary build/linux-release/bin/<product>` on the host replaces `appimage_container.py`
(target-platform b3b4de5, cpp-build 8d8bae8 or later). Tekken 3 ed09b1e: newest glibc symbol 2.35, and one paused fight
matched the Fedora build in instructions and pixels. Before a release uses it: another distribution, the other titles,
sound, 60 fps and widescreen.
