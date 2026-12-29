// The PSX controller the guest reads: the effective active-low mask, the sticks and the per-frame packet.
#include "pad_input.h"
#include "config_vars.h"
#include "core.h"
#include "game.h"
#include "game_runtime.h"
#include "render_device.h"
#ifdef PSXPORT_SDL
#include "touch_pad.h"
#endif
#include <lucent/log.h>

void Pad::init() {
  buttons = psx::input::kNoButtons;
  sticks = {};
}

// A shown or unmapped window reads the same queue; forced and replayed masks are applied after this.
void Pad::pollHostInput() {
  pumpHostInput();
  followMouseLook(false);
}

void Pad::followMouseLook(bool served) {
  mMouseLook = {};
  if (mPlayerInputSuppressed) {
    return;
  }
  const bool looking = served && game->core.runtime.mouseLook() && psx::input::mouseLookOn() && !replaying() &&
                       !game->rml_overlay.holdsInput();
#ifdef PSXPORT_SDL
  // The pointer is for the port's menu; in play it would only lie over the picture.
  game->renderDevice.window().followPointer(game->rml_overlay.holdsInput());
#endif
  mHost.followMouseLook(game->renderDevice.window(), looking);
  mMouseLook = psx::input::mouseLookFrom(mHost.takeMouseMotion());
#ifdef PSXPORT_SDL
  // A finger's drag turns the same camera, with a speed of its own and whether or not the mouse does.
  const psx::input::MouseMotion drag = mHost.touchPad().takeLook();
  if (served && game->core.runtime.mouseLook() && !replaying() && !game->rml_overlay.holdsInput()) {
    mMouseLook.x += drag.x;
    mMouseLook.y += drag.y;
  }
#endif
}

bool Pad::actionDown(std::string_view id) const {
  return !mPlayerInputSuppressed && !replaying() && mHost.actionDown(id);
}

void Pad::escape() {
  if (replaying()) {
    game->rml_overlay.openByPlayer(); // the replay owns the game's buttons
  } else {
    mEscape.press();
  }
}

void Pad::pumpHostInput() {
  if (!mPlayerInputSuppressed) {
    mHost.keys().useLayout(game->core.runtime.keyLayout(), game->core.runtime.quickSaves());
#ifdef PSXPORT_SDL
    mHost.useTouch(game->core.runtime.touchLayout(), game->core.runtime.touchButtonsShown(game->core));
#endif
  }
  const psx::input::HostPads pads =
      mHost.poll(game->renderDevice.shown(),
                 {.count = game->core.runtime.padPorts(), .keyboardAlone = game->core.runtime.keyboardPlaysAlone()});
  // An analog title reads the left stick from its bytes; a digital one gets it as the d-pad, and while it steers, its
  // bytes are in `sticks` for a title whose movement takes any angle (plan 0303).
  const auto resolve = [&](std::uint32_t port, bool analog, std::uint16_t &mask, psx::input::AnalogSticks &held) {
    mask = pads.masks[port] | (analog ? pads.stickDirections[port] : std::uint16_t{0});
    if (analog) {
      held = psx::input::analogSticks(pads.leftSticks[port], pads.rightSticks[port]);
    } else {
      held = pads.stickDirections[port] != 0 ? psx::input::analogSticks(pads.leftSticks[port], {})
                                             : psx::input::AnalogSticks{};
    }
  };
  const bool alwaysAnalog = game->core.runtime.analogPad();
  mAnalog = alwaysAnalog || game->sio.pads[0].analog;
  resolve(0, mAnalog, buttons, sticks);
  if (game->core.runtime.hostOwnsRightStick()) {
    const psx::input::AnalogSticks centred;
    sticks.rightX = centred.rightX;
    sticks.rightY = centred.rightY;
  }
  for (std::uint32_t port = 1; port < psx::input::kMaxPadPorts; ++port) {
    FurtherPlayer &player = mFurtherPlayers[port - 1];
    resolve(port, alwaysAnalog || game->sio.pads[port].analog, player.buttons, player.sticks);
    player.present = pads.present[port];
  }
  const psx::input::StickAxes camera =
      mPlayerInputSuppressed || replaying() ? psx::input::StickAxes{} : pads.rightSticks[0];
  mCameraStick = psx::input::cameraLookFrom(
      {.x = psx::input::stickDeflection(camera.x), .y = -psx::input::stickDeflection(camera.y)});
  if (!mPlayerInputSuppressed && !replaying()) {
    buttons = mEscape.apply(*game, mHost, buttons);
  }
  // The debug keys act on the one Game the host gave the player's input.
  if (mPlayerInputSuppressed) {
    return;
  }
  // Control-channel taps last this Game's input turns, the pause loop's included, so a tap releases while paused.
  mHost.injection().afterInputTurn();
  if (mHost.takePauseRequest()) {
    game->dbg_server.togglePause();
  }
  if (mHost.takeFrameStepRequest()) {
    game->dbg_server.addStep(1);
  }
  if (mHost.takeBugReportRequest()) {
    game->bugReport.request();
  }
}

psx::input::PadHeld Pad::held(std::uint32_t port) const {
  const bool alwaysAnalog = game->core.runtime.analogPad();
  if (port == 0) {
    return {.buttons = buttons, .sticks = sticks, .alwaysAnalog = alwaysAnalog, .answersDigital = mAnswersDigital};
  }
  const FurtherPlayer &player = mFurtherPlayers.at(port - 1);
  return {.buttons = player.buttons, .sticks = player.sticks, .alwaysAnalog = alwaysAnalog};
}

bool Pad::present(std::uint32_t port) const {
  return port == 0 || mFurtherPlayers.at(port - 1).present;
}

void Pad::setPlayerInputSuppressed(bool suppressed) {
  mTakeHeldOver = mPlayerInputSuppressed && !suppressed;
  mPlayerInputSuppressed = suppressed;
  mHost.setOverlayLive(&game->rml_overlay, !suppressed);
}

std::string
Pad::injectButtons(std::uint16_t bits, psx::input::InjectedPress press, int holdFrames, std::uint32_t port) {
  if (port >= game->core.runtime.padPorts()) {
    return lucent::format("pad: this title reads {} controller port(s); port {} was not pressed",
                          game->core.runtime.padPorts(),
                          port + 1);
  }
  if (press != psx::input::InjectedPress::Up) {
    if (replaying()) {
      return "pad: a pad replay owns the guest's input; nothing was pressed";
    }
    // The host queue is shared, so a press here would reach the Game that holds the player's input.
    if (mPlayerInputSuppressed) {
      return "pad: this Game does not hold the player's input; nothing was pressed";
    }
  }
  return mHost.padButtons(bits, press, holdFrames, port);
}

void Pad::serviceFrame() {
  Core *c = &game->core;
  const bool shown = game->renderDevice.shown();
  pumpHostInput();
  followMouseLook(true);
  mHostButtons = buttons;

  if (!mForcedRead) {
    mForcedRead = true;
    mForced = psx::config::forced_input();
  }
  // The forced pulse is 8 frames down, 24 up, so each press is a fresh edge; past FORCE_HOLD_AT the hold wins.
  const bool stopped = mForced.stopAt >= 0 && static_cast<long>(mFc) >= mForced.stopAt;
  if ((mForced.pulse || mForced.hold) && !stopped) {
    if (mForced.hold && *mForced.hold != psx::input::kNoButtons && mFc >= mForced.holdAt) {
      buttons = *mForced.hold;
    } else {
      buttons = (mFc % 32u) < 8u ? mForced.pulse.value_or(psx::input::kNoButtons) : psx::input::kNoButtons;
    }
  }
  mFc++;

  // Before record/replay, so the guest, the recording and a replay agree.
  if (mPlayerInputSuppressed) {
    buttons = psx::input::kNoButtons;
    sticks = {};
  }
  for (std::uint32_t port = 1; port < psx::input::kMaxPadPorts; ++port) {
    FurtherPlayer &player = mFurtherPlayers[port - 1];
    if (mPlayerInputSuppressed) {
      player.buttons = psx::input::kNoButtons;
      player.sticks = {};
    }
    player.buttons = c->runtime.playerButtons(*c, port, player.buttons);
  }
  if (game->reachingScene) {
    buttons = static_cast<std::uint16_t>(~c->runtime.panelSceneButtons(*c, mFc));
  }
  const auto held = static_cast<uint16_t>(~buttons);
  if (mTakeHeldOver) {
    mTakeHeldOver = false;
    mHeldOver = held;
  }
  mHeldOver &= held;
  buttons |= mHeldOver;

  if (!mSession.configured()) {
    mSession.configure(psx::input::PadSessionConfig{
        .recordPath = psx::config::pad_record_path(),
        .replayPath = psx::config::pad_replay_path(),
        .resumePath = psx::config::pad_resume_path(),
        .shown = shown,
        .liveInputOnly = mLiveInputOnly,
        .card =
            [this] {
              return game->memcard.snapshot();
            },
    });
  }
  const psx::input::PadSample sample = mSession.service(c->runtime.inputPhase(*c), {.mask = buttons, .sticks = sticks});
  buttons = sample.mask;
  sticks = sample.sticks;
  // Guest-pad taps count the frames the guest is served, so a paused or stepped run holds them.
  mHost.injection().afterPadFrame();
  // Edges latch only once every source has resolved to the mask the guest receives.
  mButtonEdges.sample(buttons);
  game->padProbes.service(*game, mSession.frameIndex());

  psx::input::PadDelivery delivery;
  delivery.packet = c->runtime.padAnswer(*c, packet(buttons, sticks));
  mAnswersDigital = mAnalog && delivery.packet.size == psx::input::PadPacket::kDigitalSize;

  // A BIOS InitPAD2 user is served only while its PadCardIrq handler is enqueued and enabled.
  if (!game->hle.biosPadShouldService()) {
    return;
  }
  const FurtherPlayer &second = mFurtherPlayers.front();
  delivery.slot1Connected = second.present;
  delivery.slot1Packet = packet(second.buttons, second.sticks);
  c->runtime.deliverPad(*c, delivery);
}
