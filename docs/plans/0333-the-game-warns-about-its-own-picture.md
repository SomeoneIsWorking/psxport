---
id: 0333
title: The game warns about faults in its own picture
status: in-progress
created: 2026-12-30
---

# 0333: The game warns about faults in its own picture

The user (2026-12-30): finding faults by playing the games and looking at pictures is a poor way; something should raise a warning for them.

The in-betweens and the pacing already report themselves at run end (`docs/presentation.md`, Cost and cadence). The picture does not: the
faults of the last weeks were each found by a player or by looking, though the renderer held the facts that showed them.

## What it warns about

Each comes from faults that shipped. A warning names the guest function that drew the thing, the level, the frame and the place on the screen.

| warning | how the renderer knows | would have found |
|---|---|---|
| a textured surface with depths is drawn without them | the record has both | 0330 |
| a corner sits on a screen limit, or its word and its true place disagree | the GTE's place against the packet's word | 0332 |
| two surfaces that share a corner of the model draw it at two places | the vertex places | loose pieces beside the camera (psx-spider-man 0085) |
| the wide sides show nothing where the middle is covered | a count of the pixels no draw of the frame touched, sides against middle | black ends of side paths (psx-crash 0082) |
| a surface is drawn, gone and back within three logic frames while the camera hardly moves | the draw identities the in-betweens use | shelves (psx-toy-story-2 0107), mine objects (Tomba! 2) |
| two surfaces take turns in front at the same depth | the depth test's near ties from frame to frame | flickering copies |
| the title's own culling dropped an object inside the wide picture | the title's cull owner | things that pop in at the sides |

It cannot tell what the artists meant: a wrong picture in a menu, an ugly effect or a black sky that belongs there still needs a look.

## Design

- One owner beside the frame record, on the `picture` debug channel, so a player's run pays nothing for it. Run-end lines are ordered by count,
  one per guest function and kind, never a count of what is right.
- A tour command goes through all of a title's warps, hidden and unpaced, with the camera turned at each place, and keeps one marked picture per
  warning. Then only those pictures are looked at.
- The in-game bug report adds the last seconds' warnings, so a player's report arrives with the guilty function.
- A warning proven right by the original's own picture (retail hides a ceiling for a few frames) is listed by its title with the reason, by
  guest function, never by a looser limit.

## Order

1. Surfaces without depths, corners at limits and shared corners: they are facts of the record alone. Proof: the builds before 0330 and 0332
   warn in Spider-Man, today's does not.
2. The tour command, over every title.
3. Empty sides, then flicker, then culling.

Done when a tour of every title runs without a person looking, and each fault in the table is found on the build that had it.

## Progress

- Step 1 (2026-12-30): `present::PictureWarnings`, the `warnings` command.
- Step 2 (2026-12-31): `tools/port/picture_tour.py` goes through every place of `warp ?`, about 12 s a place. Crash 3: 39 places; what it lists are
  corners rounded to whole pixels and corners beside the camera, nothing the pictures show. The race's place flag is a false alarm: a flat
  drawing whose corners were never projected. The other titles are left.
- The warnings on Enter Electro led to a true fault: issue 0336.
- 2026-12-31: a fault counts once it has lasted ten logic frames, so surfaces that pass beside the camera are left out. Toured since: Toy
  Story 2, both Tomba! games (the first halves), CTR and Crash Bash; the worst places' pictures look right.
- The `holes` channel shows every fill of the screen in magenta, so what a game leaves undrawn stands out from a black sky. Crash 2 flies its
  camera over every path of a level and counts that magenta at the sides (psx-crash, `fly` and `zones`): step 3's empty sides, by picture.
- Step 2 is through (2026-12-31): the rest of both Tomba! games, Mega Man X4 and Toy Story 2 with its own disc. No fault a player meets. What it
  flags is right in the picture: walls beside the camera, the boss's WARNING letters, whirls and light. Tomba! 2's `6/6` and `6/7` are garbage or
  hang only because the warp skips the story (psx-tomba 0070); `1/28` shows Tomba on black and is not looked into.
- Left: flicker and culling (step 3), and the warnings in the bug report.
