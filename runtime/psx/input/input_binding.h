// input_binding.h — where each PSX button stands on an SDL gamepad by custom (SDL builds only). The overlay's menu is
// steered by it whatever the player changed; what a button does in the game is key_map.h's.
#pragma once

#include "host_input.h"

#include <SDL3/SDL_gamepad.h>

#include <array>
#include <cstdint>
#include <optional>

namespace psx::input {

// A PSX button on an SDL gamepad: a button, or for L2/R2 a trigger axis. SDL's face buttons are positional,
// so Cross is the south button whatever the pad prints on it.
struct GamepadBinding {
  std::uint16_t bit;
  SDL_GamepadButton button;
  SDL_GamepadAxis trigger;
};
inline constexpr std::array kGamepadBindings{
    GamepadBinding{kButtonUp, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonRight, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonDown, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonLeft, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonStart, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonSelect, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonCross, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonCircle, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonSquare, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonTriangle, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonL1, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonR1, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonL3, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonR3, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_AXIS_INVALID},
    GamepadBinding{kButtonL2, SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_AXIS_LEFT_TRIGGER},
    GamepadBinding{kButtonR2, SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
};

inline std::optional<GamepadBinding> gamepadBinding(std::uint16_t bit) {
  for (const GamepadBinding &binding : kGamepadBindings) {
    if (binding.bit == bit) {
      return binding;
    }
  }
  return std::nullopt;
}

// The PSX button an SDL gamepad button presses, or 0.
inline std::uint16_t psxButtonOf(SDL_GamepadButton button) {
  for (const GamepadBinding &binding : kGamepadBindings) {
    if (binding.button == button) {
      return binding.bit;
    }
  }
  return 0;
}

} // namespace psx::input
