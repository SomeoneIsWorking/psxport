---
id: 0331
title: A menu page that shows which device plays for which player
status: planned
created: 2026-12-30
---

# 0331: Which device plays for which player

Asked for by the user on 2026-12-30, for every title two or more can play: a page in the menu that lists each device and the player it plays
for. No hurry: releases with the players' fixes come first.

The rule is in re-harness `game-port-structure`: whether more than one plays is no option, and who plays with what is decided by Lucent's
`player_devices` (`lucent::player_devices::Seats`), never by a second rule. Models to look at: Borderlands 2 plan 0051 and X-Men plan 0266.

## Titles

Those whose `GameRuntime::padPorts` can be more than 1: Crash Bash and Crash Team Racing (to four), Tekken 3, Mega Man X4 (co-op) and Tomba! 2
(Charles). A title with one port has no page.

## Today

`HostInput::poll` hands out the ports by itself: the keyboard and the first controller pressed drive port 1, each further controller the next
one, and with the keyboard alone on port 1 every controller goes one further. Nothing shows this and the player cannot change it.

## Design

- psxport owns it once. `HostInput` tells `Seats` of devices that come, go and are used, and `poll` reads each port's device from it. The
  fixed order above and `GameRuntime::keyboardPlaysAlone`, with its option in Crash Bash, Crash Team Racing and Tekken 3, go.
- The page is in the shared menu, reached from the title menu and from the pause menu: one row for the keyboard with the mouse and one for each
  controller, each with its player or nobody. A change counts at once, in play too. A title with its own options menu gets a row there that opens it.
- Start on a device that plays for nobody yet asks: go on as player 1, or join as the next player. In a fighting or party game the game's own
  join screen takes Start, so the question is asked only where the game has none.
- A device that is unplugged keeps its place; the game pauses when its player has nothing else to play with.
- Places are kept from run to run. Button prompts name the device each player used last. The touch screen plays for player 1.
- Mega Man X4 and Tomba! 2 have an option for the second player now. By the rule it goes: a second device that joins brings the player in. To be
  settled at the start: what the second player's device does before the game lets anyone join.

## Order

1. `Seats` in `HostInput`, with today's order as the start, seen to act the same with one player.
2. The page, in Crash Bash first, since it has the most players.
3. Tekken 3 and Crash Team Racing.
4. Joining and leaving in Mega Man X4 and Tomba! 2.

Done when two devices can be swapped on the page during play in each of these titles.
