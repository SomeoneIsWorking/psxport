---
id: 0255
title: Tekken 3, Crash Bash and CTR read one controller only
status: resolved
symptom: A second controller drives player 1, so versus and split-screen play cannot be started by two people
state_items: []
tags: [input]
created: 2026-12-22
updated: 2026-12-25
---

# Tekken 3, Crash Bash and CTR read one controller only

Found by reading, not by playing (2026-12-22, while listing features for RecompLauncher). `GameRuntime::padPorts()` is
1 unless a title overrides it, and with 1 every connected controller adds into port 1 (`HostInput::poll`). Only
Tomba! 2 and Mega Man X4 override it, for co-op. Tekken 3 needs 2 ports; CTR and Crash Bash also offer 3 and 4
players through a multitap, which `kPadPorts` (2) does not cover. Tekken 3 and Crash Bash are nearly pointless
without it, and online play (plan 0239) stands on it.

## Ports 2 to 4 on SIO0 (2026-12-25)

CTR and Crash Bash read the pads with libpad's multitap driver on SIO0, not from buffers. CTR `0x80025410` and Crash
Bash `pads_read` take one pad on each port, or four when port 1's buffer has the multitap's ID 0x80 (players 1 to 4 are
its slots A to D).

Done, on main:

- `runtime/psx/input/dual_shock.*` is the controller that was inside `Sio0`; there is one a player.
- `runtime/psx/input/multitap.*`: with a third or fourth player all four sit on a multitap in port 1, else player 2 sits on
  port 2. A slot gets its command one exchange late, as libpad expects.
- `press`, `release`, `hold` and `tap` take `p2`, `p3` and `p4`. Savestates (sio layout 13) carry the four pads.

- `HostPads` and `Pad` hold four players; `GameRuntime::playerButtons` lets a title answer for players 2 to 4 what `padAnswer`
  does for player 1.

Slot B keeps answering digital (0x41) in Crash Bash while A, C and D turn analog; its left stick goes to the game as the d-pad, so player 2 plays the
same.

## Seen, 2026-12-25

Injected controllers, from each game's own menus:

- CTR: races for two (VS. and Arcade) and for four, and a battle for four. Each person's gas and steering move their own kart only. One person
  races as before.
- Crash Bash: battles for two (Crate Crush) and four (Crate Crush, Polar Push, Pogo Pandemonium, Crashball). A press moves only its own
  person's character, read from the game's player records. With one controller the game offers one player.
- "Keyboard plays with" on both Controls pages changes and shows.
- A state saved by v0.4.0 loads in both games.

Not tried: real controllers in anyone's hands. The README's known problem goes with each title's next release.

## Tekken 3, 2026-12-25

`warp 1/0/1` with two injected controllers: the second one walks, punches, crouches and kicks with Law, the first makes Paul crouch.
On psx-tekken-3 main (its S017). The README's known problem goes with the next release.
