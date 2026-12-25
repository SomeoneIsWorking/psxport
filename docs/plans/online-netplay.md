---
id: 0239
title: Online netplay
status: planned
created: 2026-11-11
updated: 2026-12-25
---

# Online netplay

The user, 2026-11-11: ZeroTier support for the multiplayer games (OpenSU, Little Fighter, X-Men, Crash Bash and
any other multiplayer title).

The PSX titles with more than one pad (Crash Bash, CTR, Tekken 3 and the others) are local multiplayer only: the
guest has no network code to point at ZeroTier. They get input netplay, written once in psxport for every title:
each player's pad on their own machine, pads exchanged per guest frame, every peer running the same machine.

## What psxport must guarantee

- **Deterministic stepping.** The same boot image, settings that reach the guest, and pad sequence give the same
  guest state on every peer, frame for frame. CD reads are instant and synchronous by design, so disc timing does
  not vary; host wall clock, frame pacing, fps60 replays, ires and the sink never reach guest state (the fps60
  on/off leak proof already holds this for presentation).
- **Complete savestates.** Whole-machine save and load (S023) restores everything the next frame reads, cheap
  enough to take every frame; a state's hash compares two peers.
- **Input at the pad boundary.** The guest reads each port's pad through the one input owner
  (`runtime/psx/input/`, the `.pad` input phase); netplay supplies the pads for a frame there, the same seam
  `pad_record_replay` uses.
- **Desync detection.** Peers exchange a per-frame state hash; at the first mismatching frame each peer saves
  its own state and neither sends it.

## Safety: nothing a peer sends can reach the host

The user, 2026-12-22: nobody may get hacked through online play. LF2 had this hole (lf2 `0303411`, issue 0145): a
joining player loaded the host's guest memory unchecked, and guest file calls reached the whole disk.

- **No machine state is ever received.** A whole-machine state restores host-side fields as well as guest memory, so
  loading a stranger's is loading their code. States are local: rollback, and the two a desync leaves, each saved on
  the machine that made it. The load path has no network caller.
- **What crosses the wire** is fixed-size and checked before use: the protocol version, the image identity (compared,
  never loaded), the settings that reach the guest (known ids, values clamped to their ranges), pads per frame and
  state hashes. Frame and slot numbers are range-checked; a malformed datagram is dropped, and repeated ones end the
  session by name.
- **Every peer starts from a fresh boot** of its own disc with the agreed settings and an empty card. Where a title
  needs progress, a player's card is a separate message: exactly one 128 KB image, put in a throwaway card, never over
  the player's own. The guest parses it, so a crafted one can still misuse the guest; the next rule is what bounds that.
- **The guest has no host files.** Its BIOS file calls reach the disc image and the card image only, and no host path
  comes from guest memory. This is rechecked before any title ships online play, with the guest's other routes to the
  host (HLE services, native overrides that take guest sizes or addresses).
- **Joining a match under way** replays the pads from the fresh boot, or waits for the next match.

## Design

- **Transport.** UDP over any IP path: LAN, a typed address, a ZeroTier or other virtual-network address. No
  matchmaking, lobby or relay service exists or is assumed; one peer hosts, the others join by address, and LAN
  peers are found by broadcast. Interface enumeration (which address is the ZeroTier one) comes from the Lucent
  owner the xmen2 agent is adding.
- **Embedded ZeroTier.** Online setup is automatic: netplay's UDP goes through the optional Lucent ZeroTier
  component (libzt, built by the xmen2 agent) when it lands, never through hand-rolled NAT traversal. It joins a
  controller-less ad-hoc network with no account or install; a player's code is their 10-hex-digit node ID, and
  ZeroTier's public roots relay when no direct path exists (ZeroTier's infrastructure, not ours). Ad-hoc networks
  are public and IPv6 unicast only, so the session authenticates its peers itself. License: libzt's `LICENSE.txt`
  is BSL 1.1 with Change Date 2026-01-01 to Apache 2.0, and its pinned ZeroTierOne (`ext/ZeroTierOne` `c53c6bd9c3`,
  1.4.4) is BSL 1.1 with Change Date 2025-01-01 to Apache 2.0, so both are Apache 2.0 now; lwIP is BSD. Apache 2.0
  ships beside MIT with its NOTICE and license text in the distribution. A newer revision can carry a later Change
  Date, so the pin stays at a revision whose Change Date has passed. Mega Man X4's LAN co-op uses the same path.
- **Rollback, in Lucent.** The user, 2026-11-11: LF2 needs new rollback netcode, and every
  title without its own multiplayer also gets rollback netcode. So the rollback engine is title-neutral and
  lives in Lucent as one implementation: input exchange, prediction (the last pad received), rewind and resimulate,
  an input-delay setting, per-frame state-hash desync detection, and spectating if cheap. A runtime supplies four
  hooks: save state, load state, advance one frame, set the pads. psxport implements them over whole-machine
  savestates (S023) and the pad input phase, re-stepping with audio and presentation suppressed; the guest's logic
  rate is untouched (30 Hz titles stay 30 Hz). The Lucent component is built by the lucent-online session together with psxport, which
  supplies the four hooks; Crash Bash 4-player is its first proof, LF2 the second consumer. The interface is settled
  with lucent-online at phase 4. Prior art first: GGPO (MIT since 2019) and its maintained forks,
  checked against the four hooks; a fork that fits is adopted, pinned by revision. Its datagrams go through the
  Lucent ZeroTier component's sockets, never its own UDP.
- **Engine API (provisional until the GGPO check).** `lucent::rollback::Session`, built from a config of slot count,
  input bytes per slot (PSX pad: 2; LF2: 1), input delay and maximum rollback frames, over a runtime interface:

  ```cpp
  namespace lucent::rollback {
  class Runtime {
  public:
    virtual ~Runtime() = default;
    virtual void save(int slot) = 0;                              // keep this frame's state in ring slot `slot`
    virtual void load(int slot) = 0;                              // restore ring slot `slot`
    virtual void setInputs(std::span<const std::uint8_t> all) = 0; // slots x input bytes, slot-major
    virtual void advance(bool resimulating) = 0;                  // one logic frame; no audio/present while resimulating
    [[nodiscard]] virtual std::uint64_t hash() const = 0;         // state hash for desync detection
  };
  }
  ```

  The runtime owns its state storage (psxport whole-machine states, LF2 dirty-page snapshots); the engine only names
  ring slots in `[0, maxRollback]`. LF2 confirmed the interface (8 slots x 1 byte, `advance` = one guest frame).
- **Lockstep fallback.** A title whose frame cannot be re-stepped cheaply or deterministically enough waits for
  every peer's pad before each frame, with a fixed input delay.
- **Session.** The host sends the image identity and the settings that reach the guest; every peer boots its own disc
  from the start (Safety, above). A peer with a different image is refused by name.

## Phases

1. Determinism proof: two processes, one `.pad`, identical per-frame state hashes over a Crash Bash 4-player match;
   every divergence traced to its owner and fixed.
2. Per-frame savestate cost measured in load-independent units (instructions, bytes) and cut until one frame's
   save plus one re-stepped frame fit beside a normal frame.
3. Pad exchange and lockstep over loopback, then LAN, then a ZeroTier address.
   Before any title ships it: malformed, oversized and out-of-range messages sent to a running peer are all refused.
4. Rollback: the Lucent engine (GGPO fork or our own after the prior-art check) with psxport's four hooks;
   desync reports. Tell the lf2 agent the component's name when it exists.
5. Session setup in the in-window UI (host, join by address, LAN list).

The first title is Crash Bash, 4 players, one pad per machine. Mega Man X4's LAN co-op (its `docs/plans/`) uses
this owner rather than its own transport.

A player asked for Tekken 3 on 2026-12-25 (psx-tekken-3 plan 0045). With two pads, one stage and short matches it may be the easier first title: decide
at phase 1, when the determinism proof shows which of the two holds.
