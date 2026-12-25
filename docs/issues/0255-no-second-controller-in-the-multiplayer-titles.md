---
id: 0255
title: Tekken 3, Crash Bash and CTR read one controller only
status: in-progress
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

Not on main, in `scratch/dual-shock/` of the workspace's psxport checkout:

- `ports-3-and-4.py <psxport root>` makes the host side's edits: `HostPads` and `Pad` for four players and
  `GameRuntime::playerButtons`. Apply it once `GameRuntime::keyboardPlaysAlone` and `PortSharing` are committed: it edits the
  same lines. It also moves `pad_players.cpp` into `pad_input.cpp`.
- `psx-crash-bash.patch` and `psx-crash-team-racing.patch` (`git apply`): `padPorts` 4, "Keyboard plays with", and plans 0059 and
  0060. They need the edits above.

Seen in one hidden Crash Bash run: with four injected controllers the game's buffer has the multitap ID and four pads, and
each player's direction reaches its own slot. Slots B to D stayed digital (ID 0x41). Read from the driver: it sends 0x43 to
the adapter once and configures the slots only after that is refused, and the adapter then answered as a controller. It
now refuses anything but 0x42; that version builds but has not run.

Untested: a match with two or four players in either game, one player unchanged, two players on port 2, a savestate from before.

Next:

1. Apply the edits and the two patches, build both titles.
2. Run `crashbash_scout.py 4 "10 0"` and `ctr_players.py 4 <keys>` (from the titles' `scratch/film/`): do slots B to D become analog
   (0x73), and does every player move their own character or kart, with two and with four players? Then one player as before.
3. Title records: a state row each, `docs/controls.md` ("Two players"), and the README's known problem on a second controller.
4. Films (plan 0294): CTR and Crash Bash with people playing together as the main take, then Tekken 3. Mega Man X4's takes
   are done (`psx-mega-man-x4/scratch/film/takes`).

## Uncommitted, 2026-12-25 (the PC restarts)

- psxport: `GameRuntime::keyboardPlaysAlone` and `PortSharing` are edits in the working tree, with a copy in
  `scratch/dual-shock/psxport-keyboard-sharing.patch`. Commit them after a full build of the tree; not built since 739b6674.
- psx-tekken-3: "Keyboard plays with" is in its working tree, with a copy in `scratch/dual-shock/psx-tekken-3.patch`. It needs the edits above.
- Tekken 3: a fight of two starts with controller 2 pressing its keys, but no picture shows yet that controller 2 moves the second
  fighter. The next run is `scratch/dual-shock/tkrun.sh` with `tk2p.txt`. Then correct the README's second-controller line.
