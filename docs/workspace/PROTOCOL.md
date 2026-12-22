# Changing the framework

- Framework edits happen only in `~/repo/psx/psxport` (the main checkout), never in a game's `external/psxport`.
- One agent per repo, no worktrees. An agent blocked by a framework bug fixes it here: `git fetch origin`,
  rebase onto `origin/main`, stage only your own files by path, build in `build/<agent-name>`, commit, and push
  unless your brief leaves pushing to the operator.
- Games have no framework pin: `external/psxport` is this checkout, so an edit is live in every game at once
  (`WORKSPACE.md`, Framework).
