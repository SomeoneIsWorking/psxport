# Ideas

Maybes not yet asked for as work.

- **Direct demo entry for selector panels.** A panel could boot straight into its title's attract demo: once the
  guest's own init is done, call the demo-start owner the title screen's idle timeout calls, at a frame boundary like
  Tomba 2's warp, so no logo, intro or title screen runs in the panel. It needs the demo start read from each title's
  decomp and a `GameRuntime` hook each title implements. Today a panel runs its title's own Start skips in preview
  and reaches the demo when the title screen times out.
- **More versions of a game (2026-12-24).** One supported version for each game is enough for the user, so this is only a thought for a
  day when the disc check is reworked for another reason. A changed copy with the same addresses could play if each function the port
  replaces, and each table it reads, were checked by its own bytes: where they match the native code runs, elsewhere the game's own code
  does and the feature is off. Another official release has its code elsewhere and needs its own symbol map. Until then such a disc is
  refused, and the window says which version the game needs (0286).
