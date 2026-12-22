// render_check.h — a null SDL_GPU handle the run depends on ends the run.
#pragma once
#include "failure_notice.h"

#include <SDL3/SDL.h>
#include <lucent/log.h>

#define GPUCHK(p, what)                                                                                                \
  do {                                                                                                                 \
    if (!(p)) {                                                                                                        \
      lucent::error("render", "{} failed: {}", what, SDL_GetError());                                                  \
      psx::platform::failure_notice::end(2);                                                                           \
    }                                                                                                                  \
  } while (0)
