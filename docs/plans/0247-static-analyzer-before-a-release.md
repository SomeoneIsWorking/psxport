---
id: 0247
title: The static analyzer runs before a release is tagged
status: planned
created: 2026-12-22
---

# 0247 — The static analyzer runs before a release is tagged

Everyday clang-tidy runs leave out the slow static analyzer (`clang-analyzer-*`), so a local release is where it has to
run (asked for by the build-tooling agent; re-harness plan 0008, the `release` skill).

- `tools/port/publish_release.py` runs re-harness's `tidy_cache.py release <title repo> -p <build tree>` before it
  tags, and stops on a non-zero exit. It checks what changed since the last tag and needs a build tree with
  `compile_commands.json`.
- psxport runs the same for itself before a tag of its own.

## Done when

A title's release stops on an analyzer finding, before the next PSX release is tagged.
