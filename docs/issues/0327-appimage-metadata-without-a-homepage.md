---
id: 0327
title: The AppImage catalog refuses a package whose metadata has no homepage
status: resolved
symptom: the catalog's test of Tomba v0.4.4 fails with url-homepage-missing (AppImage/appimage.github.io pull request 14777)
state_items: []
tags: [release, linux]
created: 2026-12-30
updated: 2026-12-30
---

# 0327: AppImage metadata without a homepage

`appimage.py` wrote AppStream metadata with no homepage and no developer. The catalog validates it with `appstreamcli
validate-tree`, where the missing homepage is a warning, and a warning fails the test.

Fix: the generated metadata names the title's GitHub page, its issues page and the developer. The committed metadata of Crash
Bash and Mega Man X4 names them too. The packager now runs the same validation where `appstreamcli` is installed.

`appstreamcli validate` 1.1.3 passes all eleven titles' metadata. Published files are never replaced, so Tomba passes with its
next release; then `/retest` on the pull request.
