---
id: 0309
title: A quick load during a movie was refused or went wrong
status: resolved
symptom: Quick Load pressed while a movie plays did nothing; a debug state load there left the movie running or ended the program
state_items:
tags: state, movie
created: 2026-12-26
updated: 2026-12-26
---

# 0309: A quick load during a movie was refused or went wrong

Cause: the host's movie player is in no machine state. A restore replaced the guest call that was playing a movie and left the
player, and the fields it owed, running; a title that refused loads outside its levels refused them for the whole movie.

Fix: `QuickSave` ends the movie the way a skip does and waits up to 180 fields for the title to accept the load; with no such
save on disk the movie plays on. `MachineState::restore` drops a movie still open (`Fmv::abandon`). Nothing is saved while a
movie plays.

Shown on Toy Story 2: Quick Load 0, 0.05, 0.3, 1 and 3 seconds into the opening movie was refused five times before and gave
the saved level five times after. The divide by zero of psx-toy-story-2 issue 0100 came once from a debug load and was not
seen again in either build.
