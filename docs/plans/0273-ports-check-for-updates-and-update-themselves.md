---
id: 0273
title: The ports check for updates and update themselves
status: in-progress
created: 2026-12-23
---

# 0273 — The ports check for updates and update themselves

The user asked on 2026-12-23 for the ports to check for updates and to update themselves.

## Design

- The shared `self-update` module (its docs and its plan 0001) does the check, the signature check and the
  replacement. psxport integrates it once; each title gives its product name and version. Desktop only.
- The shared settings menu shows a quiet line when there is a new version, with what is new, an update button and a
  switch for the automatic check. Nothing appears during play. Any older "update available" code goes.
- How it is built, how a title turns it on and the release steps: `docs/updates.md`.
- Benefactor is the model: `tools/release.py` signs and then updates the previous version, `tools/update_check.py`
  presses the update in the game's own menu, and `self-update`'s `tools/local_release.py` tries one before a release.
- Linux and Windows packages are built on the release PC, so self-update's `release_signing.py build` records them there and
  `sign --built-here` signs only a recorded file. A title with updates keeps one package name in every release.
- The signing key stays on the release PC and is used only through the tool, never in CI. A kept CMake build folder
  remembers a test's public key and test version: clear both, and check the package holds the real ones.

## Order

1. psxport and one title (Tekken 3), proven from an installed older version to a new one on Linux and Windows.
2. The others, each with its own next release and never all at once, so that one bad update cannot reach every game.

2026-12-25: Tekken 3 v0.4.0 was built on the second machine. Its files count for signing only when they come over through `release_signing.py fetch`,
which brings the build record, and `sign` then needs `--checkout` for the tag; `publish_release.py` now passes it. v0.3.2 updated itself to
v0.4.0 from the public page, on Linux and on Windows (Wine).

2026-12-25: the macOS packages come from GitHub's machines, hold no updater and are not in Tekken 3's signed list, so a Mac player downloads each version
by hand, once more when it starts. Before macOS or the next title is turned on, raise `vendor/self-update` to 36bcef8 or later and Lucent to 5981606 or
later: they fix two faults that stopped Mac apps from updating, and `sign` then refuses a package built with its updater off.

The user wants every port to update itself (2026-12-25), so each other title gets its updater with its next release, Mac included:

- first the two pins above, checked on Tekken 3;
- on a Mac, one update from an older version to a new one is tried before any Mac package is signed, and the signing step gets a way to take the
  packages GitHub built (it signs only files recorded on the release PC today);
- the releases still go out one after another, so one bad update cannot reach every game;
- each title's notes say that this version is downloaded by hand and the ones after it install themselves.

2026-12-25: both pins are raised (self-update 0b1aa09, Lucent 5981606). Mega Man X4 is turned on: `update_check.py` passed on Linux and, under Wine, on Windows:
nothing said without a network, a release with another key refused, 1.0.0 replaced itself with 1.1.0. It ships with X4 v0.4.1.

2026-12-25: a title's updater changes its file names (no version in them), which RecompLauncher's page for the title has to follow. The next title waits
until X4 v0.4.1 has been seen to arrive there. `publish_release.py` adds the disc and macOS lines to the notes itself; a notes file does not repeat them.

2026-12-25: whether RecompLauncher follows new names by itself is not known: Tekken 3's page already looks for its unversioned names, and nobody is known to have sent them. X4's Windows and Linux names wait for its review (request 1648); until it is accepted players there
stay on the version they have, and no other title is renamed. A release without the updater keeps the old names and may go out. The macOS files of a
title with updates lose their version too, in the same release, so that each title needs one review (`package_name`). Each renamed title is
told to the coordinator, who sends it for review.

2026-12-26: `X-Psxport-Versioned-Macos=true` in a title's desktop file keeps the version in its macOS file names (Mega Man X4, whose
launchers list them that way). The updater does not run on a Mac, so nothing looks for a fixed name there.
