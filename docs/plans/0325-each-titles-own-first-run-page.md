---
id: 0325
title: Each title's own first-run page
status: in-progress
created: 2026-12-29
---

# 0325 — Each title's own first-run page

The user approved setup-ui's new layout on 2026-12-29 (38dcec3, pinned here already). The PS1 titles take it with their next group of
releases, each with a picture, an emblem and an accent colour of its own; one sheet of all eleven pages goes to the user first.

## Design

- `setup_ui::Design` (`vendor/setup-ui/include/setup_ui/design.h`, `docs/design.md` there) through `ViewOptions::design`:
  `picture`, `picture_align`, `emblem`, `accent`, and the PNG files. A title that gives none keeps the built-in look.
- `TitleIdentity` carries the title's design, `FirstRunSetup::show` passes it on; the files are the title's own and compiled in as its
  icon is. No other place in a title changes.
- The page stands before any disc is chosen, so nothing on it comes from a game: the emblem is the title's own icon art, the picture is
  drawn for the port in the same style, the accent is taken from the icon.
- The framework's words for the states (`refused_title`, `accepted_title`, ...) are written once here for all titles.

## Order

1. The design's way through `TitleIdentity` and `FirstRunSetup`.
2. Eleven pictures and accents; the sheet drawn with `setup_ui_preview`, collecting and refused, upright and wide.
3. The user's look at the sheet, then each title's next release.

Goes with 0297's look at the drive list under Wine. It follows the open defect reports.

## Progress

- 2026-12-30: steps 1 and 2. `TitleIdentity::firstRunPage` reaches `FirstRunSetup::show`; the eleven products have their page in
  `assets/first_run` (`docs/title-host.md`). The emblem is the art of the title's icon without its tile. The words of the states are
  in `first_run_setup.cpp`. Seen: all eleven collecting and refused, upright and wide, and the page in a Tekken 3 build.
- 2026-12-30: the user found the pages far too busy, the big emblem over the scene most of all. The emblem is gone, the scenes lost
  their rays, trails and flying crates, every picture is drawn darker and with half its colour (`first_run_art.py`), and the buttons'
  colours are muted. Seen: all eleven wide, Spider-Man and Tomba! upright.
- 2026-12-30, after a second look: a setup screen is basic and does not take after another port's dressed page. It is setup-ui's plain page in the
  middle with one quiet blue button in every title, over the title's scene so faint that it is only just there. Accents and `page.json` are
  gone. Spider-Man v0.4.4 went out with the darker page before this.
- 2026-12-30: the user likes Spider-Man's faint picture and asked for better ones: the other ten are drawn anew as misty dusk silhouettes, without
  outlines or props, their sun or moon beside the words. How faint a picture is lies in the drawing itself now.
- Left: each title's next release takes it.
