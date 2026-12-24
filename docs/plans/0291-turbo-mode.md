---
id: 0291
title: A turbo mode, the game a fifth faster with its music at normal speed
status: planned
created: 2026-12-24
---

# 0291: A turbo mode

The user, 2026-12-24: a turbo mode as Devil May Cry has it, gameplay at about 1.2 times the speed while the music keeps its own. A setting
that stays on for the whole game, unlike the speed-up key (0288), which is held, runs at two to four times and is silent.

## What it needs

- **Speed:** `FramePacer` already divides a frame's time by `GameSpeed::factor`, a whole number. Turbo is a factor of 1.2 there.
- **Sound stays on:** the sound chip has to run in real time while the game's fields come 1.2 times as often, so each field makes a fifth fewer
  samples. Voices and effects then keep their pitch.
- **Music keeps its tempo:** a streamed track (XA, CD audio) follows real time. A sequenced one is stepped by the game's own sound driver
  once a field, so its step is called by real time instead. That step has to be found in each title; where the same step also starts
  effects, they wait for it, up to a sixtieth of a second.
- **Smooth picture:** the in-betweens are drawn halfway between two game frames for a 60 Hz display. At 1.2 times a 30 fps game makes 36
  frames a second, so they have to be placed by time instead.
- **Speech and scenes:** a scene timed to recorded speech would run ahead of it. Movies and such scenes stay at normal speed.
- Timed parts (races, countdowns) run faster with the game, as in Devil May Cry.

## Order

1. psxport: the factor, the sound in real time and the in-betweens by time. 2. One game, played by the user.
3. The others that suit it, each with a Turbo row on its Gameplay page. Races and fighting games last, if at all.

First game: Tomba! 2, proposed 2026-12-24. What counts is that a game feels slow at its own speed and still plays well a fifth faster, not that
it resembles Devil May Cry; none here does. Tightly timed platforming (Crash) is a poor first try.
