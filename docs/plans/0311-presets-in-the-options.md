---
id: 0311
title: Presets in the options, Vanilla, Modern and Reimagined, in every title
status: in-progress
created: 2026-12-26
---

# 0311: Presets in the options

A player suggested it (psx-toy-story-2 GitHub issue 10) and the user wants it for all their games (2026-12-26). On 2026-12-29, after a player
disliked Spyro's added grass and could not find how to turn it off, the user set the three:

- **Vanilla**: as the console played it. Everything that changes the picture, speed, controls or rules is the original's.
- **Modern**: the same game with its own art, as a good PC version: wide picture, high resolution, in-betweens where the game runs at 30, steady
  geometry, right-stick camera, short loading, further view. What a new player starts with.
- **Reimagined**: Modern, and the port's own graphics over the game's: added grass, real shadows, better fire and water, solid objects, redrawn
  HUD, and whatever comes later of that kind (ambient occlusion 0252, X4's lights 0094).
- **Custom** is shown once an option a preset covers differs from all three.

The rule that sorts an option: if it draws something the game's artists did not make, it is Reimagined's. If it shows their work better, or makes
the game easier to handle, it is Modern's.

- The preset is the first row of the options, in the port's menu and in a title's own options where it has them.
- Choosing one shows what changes before it applies, and takes effect at once where the options do.
- Mods that change how the game plays (infinite lives, void-outs, co-op, the shooter mode, suit abilities, boss changes) are chosen one by one:
  Modern and Reimagined leave them as they are and they do not make a preset Custom. Vanilla turns them off.
- Key bindings, volumes, speakers, language, window and folder choices, autosave and saves are left alone.
- A pack the player added (0319) is theirs: Vanilla turns it off, the other two leave it.

Read from the code on 2026-12-29: every title's defaults are already Modern, with all of the port's own graphics off, so no existing player's
picture changes and an untouched settings file reads as Modern.

| title | Reimagined turns on |
|---|---|
| Spyro 1-3 | `more_vegetation`, `real_shadows` |
| Tomba! 2 | `SOLID_OBJECTS`, `BETTER_FIRE`, `BETTER_WATER`, better lava once built (psx-tomba plan 0183), `SEA_AND_SKY`, `SUN_SHADOWS`, `VECTOR_HUD` |
| C-12, Toy Story 2 | nothing yet: `CLEAR_VISOR` and `NO_VISOR_REFLECTION` take something away, so they stay the player's own choice |
| the others | nothing yet; a title with nothing of its own offers Vanilla and Modern only |

Step 1 is built (2026-12-30) in psxport, Spyro 1-3, Tomba! 2 and Tomba! 1 (Vanilla and Modern), and waits for the user's look at it. A title
has the row only once it asks for it (`docs/config.md` Presets). Seen on the Ally: Spyro 1 and Tomba! 2 at one spot in all three,
Tomba! 1's menu, and Custom after one changed option. Spyro 2 and 3 share Spyro 1's code and were not looked at. No release has it.

## Order

1. psxport with Spyro and Tomba! 2, the two titles that have all three. The user sees frames of the choice in both before any other title gets it.
2. After the user's yes, every other title on psxport.
3. The user's games that do not use psxport are only listed in re-harness, each with what it would need.

## Choices made in step 1

- The row is the first option: in a menu that begins with "Resume" it stands right under it. It opens a page with the presets, where the
  one under the cursor lists what it would change; choosing it applies it at once.
- Smooth shapes is by the rule not Modern's, and Reimagined's list above leaves it out. So it stays the player's own choice, like C-12's
  clear visor: Vanilla turns it off, the others leave it.
- Vanilla is shown only while the play mods and the packs are off too, since it turns them off. Modern and Reimagined ignore them.
- The three things without an option that keep 3D steady (depth, straight textures, steady vertices) and the redrawn letters follow the
  preset in use: off in Vanilla, on in the others and in Custom. The list calls them "Steady 3D".
- Modern's values are the ones a new player starts with: aspect ratio Auto, resolution Auto, draw distance Far. Any other wide shape or
  resolution is Custom.
- The game's own options (message speed, Spyro's active camera, the level map), the hits of a boss fight, the speed-up key and the camera and
  mouse directions are left alone. The mouse camera is Modern's, like the right stick's.
- Short loading, skips and autosave have no option, so Vanilla keeps them.

## Notes for the build

- Each option is a `psx::config::Var` (`docs/config.md`) or a title's `TitleIntSetting`. What it is in Vanilla, and whether it is Modern's,
  Reimagined's, a play mod or left alone, is said where it is declared; an option that says nothing is refused at start.
- The preset shown is worked out from the values, never stored.
- The box counter in Crash 1 and 2 (psx-crash plan 0085) is Modern's once the user has approved its look.
