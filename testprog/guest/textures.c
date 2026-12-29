// textures.c — known textures for reading how an emulator names its texture dumps (plan 0319). It runs by itself on any
// emulator or console: no SDK, no BIOS calls. Each case is one upload and the sprites that draw it; the texels come
// from texel(), which tools/testprog/texture_names.py repeats to try hash functions on.

typedef unsigned int u32;
typedef unsigned short u16;

#define GP0 (*(volatile u32 *)0x1F801810)
#define GP1 (*(volatile u32 *)0x1F801814)
#define I_STAT (*(volatile u32 *)0x1F801070)

__asm__(".section .text.0start,\"ax\",@progbits\n"
        ".set noreorder\n"
        ".globl _start\n"
        "_start:\n"
        "  mtc0 $zero, $12\n"
        "  lui $sp, 0x801F\n"
        "  j cstart\n"
        "  ori $sp, $sp, 0xFF00\n"
        ".set reorder\n"
        ".text\n");

static u32 xy(u32 x, u32 y) {
  return (y << 16) | (x & 0xFFFFu);
}

static void ready(void) {
  while ((GP1 & (1u << 26)) == 0u) {
  }
}

// Texel (x, y) of a case: `count` values from `first` up.
static u32 texel(u32 seed, u32 x, u32 y, u32 first, u32 count) {
  return first + ((x * 7u + y * 13u + ((x * y) >> 3) + seed) % count);
}

// A w x h halfword upload at (vx, vy) of `bits`-bit texels, the first `skip` rows of the case left out.
static void upload(u32 vx, u32 vy, u32 w, u32 h, u32 bits, u32 seed, u32 first, u32 count, u32 skip) {
  const u32 per = 16u / bits;
  u32 word = 0;
  u32 half = 0;
  ready();
  GP0 = 0xA0000000u;
  GP0 = xy(vx, vy);
  GP0 = (h << 16) | w;
  for (u32 y = 0; y < h; y++) {
    for (u32 x = 0; x < w; x++) {
      u32 packed = 0;
      for (u32 n = 0; n < per; n++) {
        packed |= texel(seed, x * per + n, y + skip, first, count) << (n * bits);
      }
      word |= packed << (16u * half);
      half ^= 1u;
      if (half == 0u) {
        GP0 = word;
        word = 0;
      }
    }
  }
}

// `count` palette entries at (vx, vy); entry 0 is clear and none blends.
static void palette(u32 vx, u32 vy, u32 count, u32 seed) {
  ready();
  GP0 = 0xA0000000u;
  GP0 = xy(vx, vy);
  GP0 = (1u << 16) | count;
  for (u32 i = 0; i < count; i += 2u) {
    const u32 a = i == 0u ? 0u : ((i * 0x123u + seed) & 0x7FFFu) | 1u;
    const u32 b = (((i + 1u) * 0x123u + seed) & 0x7FFFu) | 1u;
    GP0 = a | (b << 16);
  }
}

// A raw textured sprite of texels (u, v) w x h from the page at (px, py).
static void sprite(u32 x, u32 y, u32 px, u32 py, u32 mode, u32 u, u32 v, u32 w, u32 h, u32 cx, u32 cy) {
  ready();
  GP0 = 0xE1000400u | (px / 64u) | ((py / 256u) << 4) | (mode << 7);
  GP0 = 0x65808080u;
  GP0 = xy(x, y);
  GP0 = (((cy << 6) | (cx / 16u)) << 16) | (v << 8) | u;
  GP0 = xy(w, h);
}

static void textures(void) {
  palette(0, 480, 16, 0x0421);
  palette(16, 480, 16, 0x1234);
  palette(0, 481, 256, 0x0421);
  upload(320, 0, 16, 64, 4, 1, 0, 16, 0);           // 4-bit 64x64, every index
  upload(320, 64, 16, 64, 4, 2, 1, 9, 0);           // 4-bit 64x64, indices 1 to 9
  upload(384, 0, 64, 256, 4, 3, 0, 16, 0);          // 4-bit 256x256, drawn in parts
  upload(448, 0, 32, 64, 8, 4, 0, 256, 0);          // 8-bit 64x64, every index
  upload(448, 64, 32, 64, 8, 5, 10, 91, 0);         // 8-bit 64x64, indices 10 to 100
  upload(512, 0, 64, 64, 16, 6, 0x1000, 0x5001, 0); // direct 64x64
  upload(576, 0, 16, 32, 4, 7, 0, 16, 0);           // 4-bit 64x64 in two uploads
  upload(576, 32, 16, 32, 4, 7, 0, 16, 32);
  ready();
  GP0 = 0x80000000u; // 4-bit 64x64, a copy inside VRAM of the first
  GP0 = xy(320, 0);
  GP0 = xy(640, 0);
  GP0 = xy(16, 64);
}

void cstart(void) {
  GP1 = 0x00000000u;
  GP1 = 0x05000000u;
  GP1 = 0x06C60260u;
  GP1 = 0x07040010u;
  GP1 = 0x08000001u;
  textures();
  GP1 = 0x03000000u;
  for (u32 frame = 0;; frame++) {
    ready();
    GP0 = 0xE3000000u;
    GP0 = 0xE4000000u | 319u | (239u << 10);
    GP0 = 0xE5000000u;
    GP0 = 0x02200000u;
    GP0 = xy(0, 0);
    GP0 = xy(320, 240);
    if (frame % 60u == 0u) {
      upload(704, 0, 16, 64, 4, 100u + (frame / 60u) % 3u, 0, 16, 0); // 4-bit 64x64, three pictures in turn
    }
    sprite(0, 0, 320, 0, 0, 0, 0, 64, 64, 0, 480);
    sprite(64, 0, 320, 0, 0, 0, 0, 64, 64, 16, 480);
    sprite(128, 0, 320, 0, 0, 0, 64, 64, 64, 0, 480);
    sprite(192, 0, 384, 0, 0, 0, 192, 64, 64, 0, 480);
    sprite(256, 0, 384, 0, 0, 96, 40, 48, 64, 0, 480);
    sprite(0, 80, 448, 0, 1, 0, 0, 64, 64, 0, 481);
    sprite(64, 80, 448, 0, 1, 0, 64, 64, 64, 0, 481);
    sprite(128, 80, 512, 0, 2, 0, 0, 64, 64, 0, 0);
    sprite(192, 80, 576, 0, 0, 0, 0, 64, 64, 0, 480);
    sprite(0, 160, 640, 0, 0, 0, 0, 64, 64, 0, 480);
    sprite(64, 160, 704, 0, 0, 0, 0, 64, 64, 0, 480);
    I_STAT = ~1u;
    while ((I_STAT & 1u) == 0u) {
    }
  }
}
