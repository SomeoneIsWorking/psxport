#include "game.h"
#include "pad_input.h"

psx::input::PadHeld Pad::held(std::uint32_t port) const {
  const bool alwaysAnalog = game->core.runtime.analogPad();
  if (port == 0) {
    return {.buttons = buttons, .sticks = sticks, .alwaysAnalog = alwaysAnalog, .answersDigital = mAnswersDigital};
  }
  return {.buttons = mPort2Buttons, .sticks = mPort2Sticks, .alwaysAnalog = alwaysAnalog};
}

bool Pad::present(std::uint32_t port) const {
  return port == 0 || (port == 1 && mPort2Present);
}
