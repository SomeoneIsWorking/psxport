---
id: 0339
title: Players attach the port's own bug report to a GitHub issue
status: in-progress
created: 2026-12-31
---

# 0339 - Players attach the port's own bug report to a GitHub issue

The user, 2026-12-31: tell players how to use the built-in bug report, once it is fit for others, and that they can attach it to a GitHub issue.

It was not fit: Save left a loose folder and closed the form without saying where, the texts held the player's account name in paths, and
`state.bin` is a copy of the game's memory, which must not be posted.

## Built

- `runtime/psx/debug/report_archive.*`: a saved report gets `bug-report.zip` inside its folder. All files but `state.bin`; texts through
  `lucent::privacy::anonymise`; a file that would take the zip past 24 MB (GitHub takes 25) stays out, the largest first. The folder stays whole.
- After Save the form shows where the report lies, a button that opens the folder, and what to attach where.
- A crash cannot pack its own report, so the next start packs the newest crash report without a zip, on a thread.
- "Report a problem" in the port's menu, beside the B key, in the shared menu and the eight titles' own.

Looked at in Tomba! 2 on 2026-12-31: the menu row, the form, the page after Save, the game going on after it, the zip (18.2 MB, nearly all
of it `motion.png`; no state, no account name or home folder in its texts), and a made-up crash folder packed at the start. The button
that opens the folder was not pressed.

## Left

- In the README and shipped with: Spyro v0.5.1, Tomba! v0.4.6.
- Each title's next release puts this in its README in place of "Press B in the game to save a report …", with that repository's name:

  > Something wrong? Press B in the game, or choose Report a problem in the menu. Write what is wrong and press Save. Then open the folder it
  > shows and attach `bug-report.zip` to a [new issue](https://github.com/SomeoneIsWorking/psx-NAME/issues/new). After a crash, the port
  > packs such a report by itself at the next start, in the same `bug-reports` folder. Nothing is sent on its own. The zip holds
  > pictures of the game, the buttons pressed since the start and the memory card, and no copy of the game.

  Not before the release: the versions players have make no zip.
- The form needs a keyboard for its text; a pad cannot write in it (a Steam Deck's own on-screen keyboard can).
- Android: the row is hidden, because the folder is the app's own; it needs the system's share sheet.
- The recording of plan 0323 goes in the same zip in place of `motion.png`.
