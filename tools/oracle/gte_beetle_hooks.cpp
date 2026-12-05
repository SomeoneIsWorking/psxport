// The link-time symbols Beetle's gte.c needs in gte_compare: its projection push keeps the bound register file's
// unrounded places as psxport's GTE does, and PGXP, overclock and the widescreen hack stay off.
#include "beetle_gte.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>

extern "C" {

bool psx_gte_overclock = false;
uint8_t widescreen_hack = 0;
uint8_t widescreen_hack_aspect_ratio_setting = 0;
uint32_t gMode = 0;

void PGXP_pushSXYZ2f(float x, float y, float z, uint32_t) {
  GteRegs *regs = GTE_CurState();
  regs->places[0] = regs->places[1];
  regs->places[1] = regs->places[2];
  regs->places[2] = GtePlace{x, y, z, 0.0f, 0, 0.0f, 0};
}

int PGXP_NCLIP_valid(uint32_t, uint32_t, uint32_t) {
  return 0;
}

float PGXP_NCLIP(void) {
  return 0.0f;
}

// GTE_StateAction is linked but never called here.
int MDFNSS_StateAction(void *, int, int, void *, const char *) {
  std::fputs("gte_compare: Beetle GTE save state reached\n", stderr);
  std::abort();
}
}
