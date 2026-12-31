---
id: 345
title: A running game saves a bug report when another program asks
status: done
state_items: []
tags: [debug, bug-report, user-request]
created: 2026-12-31
---

# A running game saves a bug report when another program asks

Asked for on 2026-12-31, on the Ally: the player sees a fault (the ground shaking in Toy Story 2) and the agent has to look at
that very moment. Reading the screen from outside took the picture away from the player. The game takes the report itself,
and where a game has no way to be asked, it gets one.

- `runtime/psx/debug/report_endpoint.h`: a socket in the user's own runtime folder, `$XDG_RUNTIME_DIR/psxport/report-<pid>.sock`
  (folder 0700, socket 0600), open in every shown run. Its one request is `report <presents>`; everything else is refused.
  It takes no command, input or setting, unlike `PSXPORT_DEBUG_SERVER`, which stays a tool's.
- `runtime/psx/debug/quiet_report.*`: the report, without a form and without holding the game. The guest thread takes things into
  memory at field boundaries and presents; a thread of low priority writes them. It holds what the form's report holds
  (`guest_report.*`, now one owner for both), the settings, the end of the log, and the next presents at full size with the
  time and logic frame of each. The pictures stop at 512 MB.
- `runtime/psx/render/readback_queue.*`: GPU pictures to host memory with nobody waiting.
- `tools/save_report.py`: the client; over ssh it runs from standard input.

openSU's port SDK and `game-suspend` were looked at first. The SDK's link is the port's own connection to openSU, with openSU
asking, so a game started without openSU has none; `game-suspend` keeps a file and has no transport.

Seen on Tomba! 2, hidden and at real speed, Ally and Fedora PC (2026-12-31): 30 and 64 presents of play at 1920x1080 saved while the game
went on, the machine state loads, other requests are refused, the socket is gone after the run, and the form's report still
saves. Cost to the game's thread: 14 to 28 ms once, at the machine state, which makes one or two presents about 10 ms late (the
quick save's own cost), and under 1 ms for nearly every present taken. The answer comes after 4 s for 30 presents, 9 s for 64.

A game held by its open menu takes no request (it is refused after five seconds). That refusal has not been seen yet. Windows, macOS and Android have no endpoint:
Windows needs a named pipe, macOS another folder; both keep the report in the game.
