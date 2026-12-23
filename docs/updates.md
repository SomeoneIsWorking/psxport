# Updates

A released desktop port looks for its own newer release, says so quietly in the settings menu, and replaces itself when
the player asks. The shared `self-update` module (`vendor/self-update`) does the check, the signature and the
replacement; psxport gives it the title and draws the rows. Plan 0273.

| piece | role |
|---|---|
| `tools/port/product_updates.py` | whether a title has updates, the two public keys, the values one build is made with, and the audit that a finished package holds exactly those |
| `cmake/product_updates.cmake`, `runtime/psx/host/update_identity.*` | those values in the program |
| `runtime/psx/host/self_updater.*` behind `product_updates.h` | the module's life in the process: `startup` first in `main`, the quiet check, the press, the confirmation once the new version runs, `finish` last |
| `runtime/ui/update_rows.*` | the menu's notice, button, switch and what is new |
| `tools/port/update_check.py` | the whole update, tried on real packages against a release on this computer |
| `tools/port/publish_release.py` | builds, signs, publishes, then updates the release before |

## What has the updater

Only a package built for a release (`consumer_build.py --release-version vX.Y.Z`, which `appimage_container.py` and
`publish_release.py` pass) of a title that turned it on, for Linux and Windows. Every other build has the values removed
from its CMake cache and no updater code. A macOS app has none until an update has been tried on a Mac; the Android app
has none. The menu's rows are hidden where there is no updater, and in a game that RecompLauncher or Quiver started
(`RECOMPLAUNCHER=1`): they bring new versions themselves.

## What the player sees

- Nothing during play and nothing when the check fails. At most once a day a start asks GitHub for the newest release.
- With a newer one out, the menu has a line at its top, and its About page an `Update to X` row with what is new under it.
  The press fetches and checks it in the background; the row then says `Restart to Update`, and a second press closes the
  game and starts the new version. The version before is kept until the new one has run.
- `Look for Newer Versions Once a Day` turns the check off; `Check Now` still asks.

## Turning a title on

1. Add `X-Psxport-Updates=true` to its `packaging/linux/<app-id>.desktop`.
2. A title with a menu of its own (`assets/menu/menu.rml`) adds the rows of `assets/rml/menu.rml`: `#update_notice` outside the
   panes, and `#updates` with `action="update"`, `toggle="update_check"` and `#update_details`. A title on the framework's
   menu has them.
3. `update_check.py linux --product <product>` and `update_check.py windows --product <product>` pass, and their pictures
   in `build/update-check/` look right.
4. Release it by itself, never together with another title: one bad update must not reach every game. This release is the first that can update, so a player fetches
   it by hand one last time.

From then on each package has one name in every release (`Tekken_3_Revamped-x86_64.AppImage`,
`Tekken_3_Revamped-windows-x86_64.zip`), because the version before asks for that name. Neither the desktop entry's `Name=` nor
the repository may change afterwards: the installed versions know the title by them.

## Release steps of a title with updates

From the clean title root, with `P=external/psxport/tools/port/publish_release.py`:

1. `$P build --product <product> --tag vX.Y.Z`. self-update's `release_signing.py build` runs the packaging and notes which commits
   the packages came from; the audit reads the keys, version and repository back out of them.
2. Play both packages.
3. `$P publish --tag vX.Y.Z --changes notes.md`. It tags the commit here, signs the packages, and only then pushes the tag and
   uploads a draft. The draft becomes public when GitHub holds exactly the signed files. The notes are what players read
   under the menu's update row, so they are plain text about the game.
4. `$P update-previous --product <product> --tag vX.Y.Z`: the packages of the release before update themselves from the
   public page.

The private key is used only by `release_signing.py` on the release PC. It is never read by another tool, copied, printed or
put in CI.

## Evidence

2026-12-24, Tekken 3 with a test key, `update_check.py` on the packages the release tools make: the AppImage and, under Wine, the
Windows archive (installed in a folder named `Spiele ż`) each found 1.1.0 from 1.0.0, fetched and checked it, replaced themselves,
started as 1.1.0 and started again. A release signed with another key left every installed file as it was. With no network the game
played on and said nothing until asked. The same with both packages built under `release_signing.py build` and signed with
`sign --built-here` and a test key; a package with one byte added was refused. A build with the real keys in the same kept build
folders passed the audit with the right version and only the two real keys. Not tried:
`compare` and the draft on GitHub, a real Windows PC, the public release page, macOS.

## Traps

- The updater always builds from the pinned `vendor/self-update`, never from a sibling checkout as the other shared libraries do.

- A kept build folder remembers a trial's key and version in its CMake cache. `consumer_build.py` sets or removes every
  value on each configure, and the audit refuses a package with any other key or version.
- A hidden run makes no check of its own unless `PSXPORT_UPDATE_CHECK` is set. `PSXPORT_UPDATE_API` points it at another
  release server.
- The AppImage's own update information names the `.zsync` with the version in its name for a title without updates, and
  without it for one with. AppImageUpdate on a release from before the change therefore finds nothing.
