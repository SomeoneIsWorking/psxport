// class Pad: the controller as the guest sees it (c->game->pad). It resolves host, forced and
// replayed input into one active-low mask (and, for a title reading the analog packet, the sticks) per pad frame
// and delivers the packet; HostInput owns the host.
#pragma once
#include "active_low_edges.h"
#include "camera_stick.h"
#include "diagnostic_config.h"
#include "dual_shock.h"
#include "escape_key.h"
#include "host_input.h"
#include "pad_record_replay.h"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

class Core;
class Game;

class Pad {
public:
  explicit Pad(psx::input::HostInput &host) : mHost(host) {}

  Game *game = nullptr;
  uint16_t buttons = psx::input::kNoButtons; // current effective mask, active-low (0 bit = pressed)
  psx::input::AnalogSticks sticks; // current effective sticks; for a digital title the left one alone, while it steers

  // The pad answers in analog mode: the title declares it reads the analog packet (GameRuntime::analogPad) or its
  // driver switched the controller-port DualShock to analog. The guest gets ID 0x73 and the sticks.
  bool analog() const {
    return mAnalog;
  }
  // The title turned this frame's analog packet into a digital one (GameRuntime::padAnswer).
  bool answersDigital() const {
    return mAnswersDigital;
  }
  // The packet a pad answering `mask` and `sticks` sends.
  psx::input::PadPacket packet(uint16_t mask, psx::input::AnalogSticks padSticks) const {
    return mAnalog ? psx::input::PadPacket::analog(mask, padSticks) : psx::input::PadPacket::digital(mask);
  }

  void init(); // nothing pressed

  // The one host-input pump: resolves the host mask and the P / '.' / B debug keys, advancing no frame. Called on its
  // own by a pause or a movie, which let the mouse go.
  void pollHostInput();

  // Once per pad frame: resolve every source into `buttons`, record or replay it, run the pad-frame
  // probes and deliver the packet. Advances the pad-frame clock.
  void serviceFrame();

  // This pad frame's mask from the keyboard and gamepads, the virtual one included, before forced and replayed input.
  uint16_t hostButtons() const {
    return mHostButtons;
  }

  // What the player on `port` (0 is player 1) holds, as their controller answers it. Past player 1 live host input
  // only: forced input, recording and replay serve port 1.
  psx::input::PadHeld held(std::uint32_t port) const;
  // Whether a controller sits there. Player 1's always does.
  bool present(std::uint32_t port) const;

  // Port 1's right stick as a title camera's look, -1..1 an axis past the dead zone, after the player's inversion; +x
  // looks right, +y up. Centred while a pad replay feeds the guest or another Game holds the player's input; the .pad
  // recording carries the stick only as the analog packet's bytes.
  psx::input::CameraLook cameraStick() const {
    return mCameraStick;
  }

  // How far the mouse turned a title's camera this pad frame, in counts after the player's sensitivity and inversion;
  // +x right, +y down. A distance, not a held speed: it is added to the camera once per pad frame. Zero unless
  // GameRuntime::mouseLook, while a pad replay feeds the guest or another Game holds the player's input, and while the
  // menu, a pause or a movie has the mouse; the .pad recording does not carry it.
  psx::input::MouseMotion mouseLook() const {
    return mMouseLook;
  }
  // Whether an action of the title's own (a KeyLayout entry without a PSX button) is held. False while another Game
  // holds the player's input and while a pad replay feeds the guest; the .pad recording does not carry it.
  bool actionDown(std::string_view id) const;

  // Esc, or a menu button, with none of the port's menus open.
  void escape();

  // Edges of the final mask; consumers decide what an edge means.
  void resetButtonEdges(uint16_t current = psx::input::kNoButtons) {
    mButtonEdges.reset(current);
  }
  bool pressedButton(uint16_t mask) const {
    return mButtonEdges.pressed(mask);
  }

  // The in-memory recording `padrec save` and bug reports cut from; nframes = 0 saves all.
  size_t recordedFrames() const {
    return mSession.recording().totalFrames();
  }
  bool saveRecording(const char *path, size_t nframes) const {
    return mSession.saveRecording(path, nframes);
  }
  // The same recording as its file's bytes.
  std::vector<std::uint8_t> encodedRecording() const {
    return mSession.recording().encode();
  }
  const std::vector<std::uint8_t> &recordingStartCard() const {
    return mSession.startCardImage();
  }
  const psx::input::CardIdentity &recordingCard() const {
    return mSession.recording().card();
  }
  // The recording's file on disk, written as it plays; empty when this run streams none.
  const std::string &recordingFile() const {
    return mSession.sinkPath();
  }
  // A pad replay is feeding the guest; it replaces live input, the virtual gamepad included.
  bool replaying() const {
    return mSession.replayPending();
  }
  // A PSXPORT_PAD_RESUME replay still feeding the guest: the run is unpaced and unheard.
  bool fastForwarding() const {
    return mSession.fastForwarding();
  }

  // A host-only screen: live input, no recording sink and no replay. Call before the first serviceFrame().
  void useLiveInputOnly() {
    mLiveInputOnly = true;
  }
  // The host owns the player's input; the guest, the recording and a replay all see nothing pressed,
  // the P / '.' / B debug keys do nothing here and this Game's overlay takes no host events. When the input
  // comes back, buttons still held from the host's screen stay hidden from the guest until released.
  void setPlayerInputSuppressed(bool suppressed);
  bool holdsPlayerInput() const {
    return !mPlayerInputSuppressed;
  }

  // The one way to press PSX buttons (kButton bits, active high) on port `port`'s virtual gamepad (0 is port 1). A
  // press is refused, with the reason as the reply, while a pad replay feeds the guest, another Game holds the
  // player's input, or the title reads no such port.
  std::string
  injectButtons(std::uint16_t bits, psx::input::InjectedPress press, int holdFrames, std::uint32_t port = 0);

private:
  void pumpHostInput();
  // Whether this Game's camera has the mouse from now on; another Game's hold is not this one's to change.
  void followMouseLook(bool served);

  psx::input::HostInput &mHost;
  psx::input::EscapeKey mEscape;
  ActiveLowEdges mButtonEdges;
  bool mForcedRead = false;
  psx::config::ForcedInput mForced;
  uint32_t mFc = 0; // pad frames serviced, the forced pulse's clock
  uint16_t mHostButtons = psx::input::kNoButtons;
  struct FurtherPlayer {
    std::uint16_t buttons = psx::input::kNoButtons;
    psx::input::AnalogSticks sticks;
    bool present = false;
  };
  std::array<FurtherPlayer, psx::input::kMaxPadPorts - 1> mFurtherPlayers; // player 2 first
  psx::input::CameraLook mCameraStick;
  psx::input::MouseMotion mMouseLook;
  bool mAnalog = false;
  bool mAnswersDigital = false;
  psx::input::PadRecordReplay mSession;
  bool mLiveInputOnly = false;
  bool mPlayerInputSuppressed = false;
  // Active high: held across the hand-over, hidden until released.
  uint16_t mHeldOver = 0;
  bool mTakeHeldOver = false;
};
