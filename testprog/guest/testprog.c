// testprog.c — the framework test program: scenes of planted draws whose owner rows are known.
// Built freestanding for mipsel (tools/testprog/build_testprog.py); no SDK, no BIOS calls.

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;

#define GP0 (*(volatile u32 *)0x1F801810)
#define GP1 (*(volatile u32 *)0x1F801814)
#define GPUREAD (*(volatile u32 *)0x1F801810)
#define D2_MADR (*(volatile u32 *)0x1F8010A0)
#define D2_BCR (*(volatile u32 *)0x1F8010A4)
#define D2_CHCR (*(volatile u32 *)0x1F8010A8)
#define D6_MADR (*(volatile u32 *)0x1F8010E0)
#define D6_BCR (*(volatile u32 *)0x1F8010E4)
#define D6_CHCR (*(volatile u32 *)0x1F8010E8)
#define DPCR (*(volatile u32 *)0x1F8010F0)

#define OT_LENGTH 16
#define POOL_WORDS 32768
#define SCENE_FRAMES 240
#define NO_SCENE 0xFFFFFFFFu

// LoopingOt ends the session with a refused draw-list cycle; BenchField is the benchmark load; the scenes from Feedback
// on draw into VRAM off screen for testprog/host's `vramcheck`. They run only when requested.
enum Scene {
  TurningSquare,
  Drifter,
  MmioPort,
  BlockDmaPort,
  ReusedSlot,
  OverwrittenSquare,
  CycledSceneCount,
  LoopingOt = CycledSceneCount,
  BenchField,
  Feedback,
  CopyDrawn,
  ClutDrawn,
  ReadDrawn,
  Mask,
  Semi,
  UploadMid,
  State,
  SceneCount
};

// What square_draw reads.
struct Square {
  s32 x;
  s32 y;
  u32 angle; // 1/64 turns
  u32 color;
};

u32 ot[2][OT_LENGTH];
u32 pool[2][POOL_WORDS];
u32 *cursor;
u32 buffer;
u32 frame_counter;
u32 frame_fields;
// The field of the frame each VSync call ends: 0 is the first after the frame was drawn.
volatile u32 frame_field;
u32 scene;
u32 scene_frames;
u32 scene_start;
u32 requested_scene = NO_SCENE;
struct Square squares[2];
u32 dma_tile[4];
// LO and HI of each divide case, in testprog/host/debug_menu.h kDivideCases order.
u32 divide_results[7][2];
// The checked scene's rect as GPUREAD returned it after the scene drew, halfwords row by row; the rect (x, y, width,
// height), the frame it drew in and the frame its scene began.
#define CHECK_WIDTH 96
#define CHECK_HEIGHT 32
u32 check_pixels[CHECK_WIDTH * CHECK_HEIGHT / 2];
u32 check_frame;
u32 check_rect[4];

// Q12 sine of a 1/64 turn, the first quarter.
const s16 sine_quarter[17] = {
    0, 402, 799, 1189, 1567, 1931, 2276, 2598, 2896, 3166, 3406, 3612, 3784, 3920, 4017, 4076, 4096};

void vsync(u32 mode);

// The facts the host reads at the load address + 12 (testprog/host/facts.h): magic, VSync, the OT,
// its length, the packet cursor, the sine table and the words the frame driver and the debug menu use.
__asm__(".section .text.0start,\"ax\",@progbits\n"
        ".set noreorder\n"
        ".globl _start\n"
        "_start:\n"
        "  lui $sp, 0x801F\n"
        "  j cstart\n"
        "  ori $sp, $sp, 0xFF00\n"
        "  .word 0x54505350\n"
        "  .word vsync\n"
        "  .word ot\n"
        "  .word 16\n"
        "  .word cursor\n"
        "  .word sine_quarter\n"
        "  .word frame_counter\n"
        "  .word frame_fields\n"
        "  .word scene\n"
        "  .word requested_scene\n"
        "  .word buffer\n"
        "  .word divide_results\n"
        "  .word check_pixels\n"
        "  .word check_frame\n"
        "  .word check_rect\n"
        "  .word scene_start\n"
        "  .word frame_field\n"
        ".set reorder\n"
        ".text\n");

// Divides with the compiler's guard sequences the recompiler strips, and bare: (a0 / a1) -> LO, HI at a2.
void divide_guarded(s32 dividend, s32 divisor, u32 *out);
void divide_guarded_unsigned(u32 dividend, u32 divisor, u32 *out);
void divide_bare(s32 dividend, s32 divisor, u32 *out);
void divide_bare_unsigned(u32 dividend, u32 divisor, u32 *out);
__asm__(".text\n"
        ".set noreorder\n"
        ".set noat\n"
        ".globl divide_guarded\n"
        "divide_guarded:\n"
        "  .word 0x0085001A\n" // div a0, a1
        "  bnez $a1, 1f\n"
        "  nop\n"
        "  break 7\n"
        "1:\n"
        "  li $at, -1\n"
        "  bne $a1, $at, 2f\n"
        "  lui $at, 0x8000\n"
        "  bne $a0, $at, 2f\n"
        "  nop\n"
        "  break 6\n"
        "2:\n"
        "  mflo $t0\n"
        "  mfhi $t1\n"
        "  sw $t0, 0($a2)\n"
        "  jr $ra\n"
        "  sw $t1, 4($a2)\n"
        ".globl divide_guarded_unsigned\n"
        "divide_guarded_unsigned:\n"
        "  .word 0x0085001B\n" // divu a0, a1
        "  bnez $a1, 3f\n"
        "  nop\n"
        "  break 7\n"
        "3:\n"
        "  mflo $t0\n"
        "  mfhi $t1\n"
        "  sw $t0, 0($a2)\n"
        "  jr $ra\n"
        "  sw $t1, 4($a2)\n"
        ".globl divide_bare\n"
        "divide_bare:\n"
        "  .word 0x0085001A\n"
        "  mflo $t0\n"
        "  mfhi $t1\n"
        "  sw $t0, 0($a2)\n"
        "  jr $ra\n"
        "  sw $t1, 4($a2)\n"
        ".globl divide_bare_unsigned\n"
        "divide_bare_unsigned:\n"
        "  .word 0x0085001B\n"
        "  mflo $t0\n"
        "  mfhi $t1\n"
        "  sw $t0, 0($a2)\n"
        "  jr $ra\n"
        "  sw $t1, 4($a2)\n"
        ".set at\n"
        ".set reorder\n");

// A MIPS divide never traps: n / 0 gives LO = -1 or 1 by n's sign and HI = n; INT_MIN / -1 gives INT_MIN, 0.
static void divide_cases(void) {
  divide_guarded_unsigned(0x2D6FFCu, 0u, divide_results[0]);
  divide_guarded(5, 0, divide_results[1]);
  divide_guarded(-5, 0, divide_results[2]);
  divide_guarded((s32)0x80000000u, -1, divide_results[3]);
  divide_bare(7, -2, divide_results[4]);
  divide_bare_unsigned(7u, 0u, divide_results[5]);
  divide_bare((s32)0x80000000u, -1, divide_results[6]);
}

static s32 sine(u32 angle) {
  const u32 a = angle & 63u;
  if (a <= 16u) {
    return sine_quarter[a];
  }
  if (a <= 32u) {
    return sine_quarter[32u - a];
  }
  if (a <= 48u) {
    return -sine_quarter[a - 32u];
  }
  return -sine_quarter[64u - a];
}

static u32 xy(s32 x, s32 y) {
  return ((u32)y << 16) | ((u32)x & 0xFFFFu);
}

static u32 *packet(u32 words) {
  u32 *p = cursor;
  cursor += words + 1u;
  return p;
}

static void link(u32 *p, u32 words, u32 depth) {
  u32 *entry = &ot[buffer][depth];
  p[0] = (words << 24) | (*entry & 0x00FFFFFFu);
  *entry = (u32)p & 0x00FFFFFFu;
}

u32 vsync_calls;

// The host binds libetc VSync here, ending the guest turn at each field; the body only runs without it.
__attribute__((noinline)) void vsync(u32 mode) {
  vsync_calls += 1u + mode;
}

// A flat square turned by `angle`, one POLY_F4.
__attribute__((noinline)) void square_draw(struct Square *square) {
  static const s32 kCorners[4][2] = {{-24, -24}, {24, -24}, {-24, 24}, {24, 24}};
  const s32 s = sine(square->angle);
  const s32 c = sine(square->angle + 16u);
  u32 *p = packet(5);
  p[1] = 0x28000000u | square->color;
  for (u32 i = 0; i < 4u; i++) {
    const s32 cx = kCorners[i][0];
    const s32 cy = kCorners[i][1];
    p[2 + i] = xy(square->x + ((cx * c - cy * s) >> 12), square->y + ((cx * s + cy * c) >> 12));
  }
  link(p, 5, 4);
}

// Still: the same TILE every frame.
__attribute__((noinline)) void backdrop_draw(void) {
  u32 *p = packet(3);
  p[1] = 0x60202040u;
  p[2] = xy(0, 200);
  p[3] = xy(320, 40);
  link(p, 3, OT_LENGTH - 1);
}

// Moving: a TILE that steps across the screen.
__attribute__((noinline)) void drifter_draw(void) {
  u32 *p = packet(3);
  p[1] = 0x6000C0FFu;
  p[2] = xy(20 + (s32)(frame_counter * 3u % 260u), 40);
  p[3] = xy(32, 32);
  link(p, 3, 6);
}

// Drawn through GP0 itself after the list: no packet in RAM, so the port names it.
__attribute__((noinline)) void mmio_bar_draw(void) {
  GP0 = 0x60FF8000u;
  GP0 = xy(20 + (s32)(frame_counter * 2u % 260u), 120);
  GP0 = xy(40, 16);
}

// Drawn by a block DMA of a TILE: a port again, through the other entry.
__attribute__((noinline)) void dma_bar_draw(void) {
  dma_tile[0] = 0x6080FF80u;
  dma_tile[1] = xy(20 + (s32)(frame_counter * 4u % 260u), 150);
  dma_tile[2] = xy(40, 16);
  D2_MADR = (u32)dma_tile;
  D2_BCR = 3u | (1u << 16);
  D2_CHCR = 0x01000201u;
}

// A full-screen semi-transparent TILE in a ring of buckets: bucket 3 links back to bucket 10, so the list never ends.
__attribute__((noinline)) void looping_ot_draw(void) {
  u32 *p = packet(3);
  p[1] = 0x62404040u;
  p[2] = xy(0, 0);
  p[3] = xy(320, 240);
  link(p, 3, 8);
  ot[buffer][3] = (u32)&ot[buffer][10] & 0x00FFFFFFu;
}

// Other code storing over the square's command word before the list is submitted: the packet is its writer's.
__attribute__((noinline)) void amend_draw(void) {
  u32 *p = (u32 *)(0x80000000u | (ot[buffer][4] & 0x00FFFFFFu));
  p[1] = 0x28000000u | ((frame_counter * 8u) & 0xFFu) << 16 | 0x40E0u;
}

// The benchmark's texture: 64x64 4-bit texels at (640, 0), its CLUT at (0, 480).
#define BENCH_TEXTURE_X 640
#define BENCH_CLUT_Y 480
#define BENCH_COLUMNS 20
#define BENCH_ROWS 15
#define BENCH_LAYERS 4

static void upload_words(u32 x, u32 y, u32 w, u32 h, const u32 *words, u32 count) {
  GP0 = 0xA0000000u;
  GP0 = xy((s32)x, (s32)y);
  GP0 = (h << 16) | w;
  for (u32 i = 0; i < count; i++) {
    GP0 = words[i];
  }
}

// Concentric rings of the 16 CLUT entries.
static void bench_texture(void) {
  static u32 row[8];
  for (u32 y = 0; y < 64u; y++) {
    for (u32 word = 0; word < 8u; word++) {
      u32 packed = 0;
      for (u32 n = 0; n < 8u; n++) {
        const s32 dx = (s32)(word * 8u + n) - 32;
        const s32 dy = (s32)y - 32;
        packed |= ((u32)((dx * dx + dy * dy) >> 6) & 15u) << (n * 4u);
      }
      row[word] = packed;
    }
    upload_words(BENCH_TEXTURE_X, y, 16, 1, row, 8);
  }
}

// A CLUT cycled each frame, uploaded from the list ahead of the triangles that use it.
__attribute__((noinline)) void bench_clut_draw(void) {
  u32 *p = packet(11);
  p[1] = 0xA0000000u;
  p[2] = xy(0, BENCH_CLUT_Y);
  p[3] = (1u << 16) | 16u;
  for (u32 i = 0; i < 8u; i++) {
    const u32 a = (i * 2u + frame_counter) & 15u;
    const u32 b = (i * 2u + 1u + frame_counter) & 15u;
    p[4 + i] = (a * 2u) | ((31u - a * 2u) << 5) | ((a + 8u) << 10) |
               (((b * 2u) | ((31u - b * 2u) << 5) | ((b + 8u) << 10)) << 16);
  }
  link(p, 11, OT_LENGTH - 2);
}

// One POLY_GT3.
static void bench_triangle(const s32 *v, const u32 *uv, u32 depth, u32 semi, u32 shade) {
  u32 *p = packet(9);
  const u32 clut = (u32)(BENCH_CLUT_Y << 6) << 16;
  const u32 page = (u32)(BENCH_TEXTURE_X / 64) << 16;
  p[1] = (semi ? 0x36000000u : 0x34000000u) | shade;
  p[2] = xy(v[0], v[1]);
  p[3] = clut | uv[0];
  p[4] = (shade ^ 0x404040u);
  p[5] = xy(v[2], v[3]);
  p[6] = page | uv[1];
  p[7] = (shade ^ 0x204020u);
  p[8] = xy(v[4], v[5]);
  p[9] = uv[2];
  link(p, 9, depth);
}

// Layers of textured Gouraud quads over the whole screen, all but the back one semi-transparent, their corners
// wobbling with the frame.
__attribute__((noinline)) void bench_draw(void) {
  static const u32 kUv[2][3] = {{0x0000u, 0x003Fu, 0x3F00u}, {0x003Fu, 0x3F3Fu, 0x3F00u}};
  bench_clut_draw();
  for (u32 layer = 0; layer < BENCH_LAYERS; layer++) {
    const u32 depth = 12u - layer * 2u;
    for (u32 row = 0; row < BENCH_ROWS; row++) {
      for (u32 column = 0; column < BENCH_COLUMNS; column++) {
        const u32 phase = frame_counter + row * 3u + column * 5u + layer * 11u;
        const s32 wobble = sine(phase) >> 10;
        const s32 x0 = (s32)(column * 16u) + wobble;
        const s32 y0 = (s32)(row * 16u) - wobble;
        const s32 x1 = x0 + 18;
        const s32 y1 = y0 + 18;
        const s32 a[6] = {x0, y0, x1, y0, x0, y1};
        const s32 b[6] = {x1, y0, x1, y1, x0, y1};
        const u32 shade = ((row * 16u) << 16) | ((column * 12u) << 8) | (layer * 60u);
        bench_triangle(a, kUv[0], depth, layer != 0u, shade & 0x7F7F7Fu);
        bench_triangle(b, kUv[1], depth, layer != 0u, shade & 0x7F7F7Fu);
      }
    }
  }
}

// The checked scenes work in VRAM off screen, x 512-639, y 256-511, each in its own rect.
static void draw_area_all(void) {
  GP0 = 0xE3000000u;
  GP0 = 0xE4000000u | (511u << 10) | 1023u;
  GP0 = 0xE5000000u;
}

static void tile(s32 x, s32 y, s32 w, s32 h, u32 color) {
  GP0 = 0x60000000u | color;
  GP0 = xy(x, y);
  GP0 = xy(w, h);
}

// A 32x32 pattern that changes every frame: a backing tile and an inner one.
static void pattern(s32 x, s32 y) {
  tile(x, y, 32, 32, ((frame_counter * 7u) & 0xFFu) | 0x204000u);
  tile(x + 4 + (s32)(frame_counter % 8u), y + 8, 16, 12, (((frame_counter * 13u) & 0xFFu) << 8) | 0x0000E0u);
}

// A raw textured 32x32 sprite at x, y sampling `uv` (v << 8 | u) of the page E1 selects with `clut`.
static void sprite(s32 x, s32 y, u32 clut, u32 page, u32 uv) {
  GP0 = 0xE1000400u | page;
  GP0 = 0x65808080u;
  GP0 = xy(x, y);
  GP0 = (clut << 16) | uv;
  GP0 = xy(32, 32);
  GP0 = 0xE1000400u;
}

// The 15-bit page at (512, 256) that holds every checked rect.
#define CHECK_PAGE ((2u << 7) | (1u << 4) | 8u)

// Drawn, then sampled as a 15-bit texture in the same frame.
__attribute__((noinline)) void feedback_draw(void) {
  draw_area_all();
  pattern(512, 256);
  sprite(576, 256, 0, CHECK_PAGE, 0);
}

// Drawn, then copied VRAM to VRAM in the same frame.
__attribute__((noinline)) void copy_drawn_draw(void) {
  draw_area_all();
  pattern(512, 320);
  GP0 = 0x80000000u;
  GP0 = xy(512, 320);
  GP0 = xy(576, 320);
  GP0 = xy(32, 32);
}

// A CLUT drawn pixel by pixel, then used by a 4-bit sprite of the benchmark's texture in the same frame.
__attribute__((noinline)) void clut_drawn_draw(void) {
  draw_area_all();
  for (u32 i = 0; i < 16u; i++) {
    GP0 = 0x68000000u | ((i * 16u) << 16) | (((i * 5u + frame_counter) & 0xFFu) << 8) | (255u - i * 16u);
    GP0 = xy(512 + (s32)i, 400);
  }
  // The CLUT cache keeps last frame's dots until GP0 01 empties it.
  GP0 = 0x01000000u;
  sprite(576, 400, (400u << 6) | (512u / 16u), BENCH_TEXTURE_X / 64, 0);
}

// Tiles of each fixed size and a flat axis-aligned quad, read back over an odd-sized rect at an odd x.
__attribute__((noinline)) void read_drawn_draw(void) {
  const s32 x = 513;
  const s32 y = 289;
  draw_area_all();
  tile(x, y, 95, 31, ((frame_counter * 3u) & 0xFFu) | 0x306000u);
  GP0 = 0x68000000u | (((frame_counter * 9u) & 0xFFu) << 16) | 0xF0F0u;
  GP0 = xy(x + 1, y + 1);
  GP0 = 0x7000F000u | ((frame_counter * 5u) & 0xFFu);
  GP0 = xy(x + 4, y + 4);
  GP0 = 0x78800000u | (((frame_counter * 11u) & 0xFFu) << 8);
  GP0 = xy(x + 16, y + 8);
  GP0 = 0x28000000u | (((frame_counter * 17u) & 0xFFu) << 16) | 0x00C0u;
  GP0 = xy(x + 40, y + 2);
  GP0 = xy(x + 70, y + 2);
  GP0 = xy(x + 40, y + 22);
  GP0 = xy(x + 70, y + 22);
  tile(x + 72 + (s32)(frame_counter % 8u), y + 10, 12, 14, 0x20E0E0u ^ ((frame_counter & 0xFu) << 4));
}

static void mask_mode(u32 bits) {
  GP0 = 0xE6000000u | bits;
}

// Tiles drawn with the mask bit set, then over them with the mask checked: protected pixels survive.
__attribute__((noinline)) void mask_draw(void) {
  const s32 x = 512;
  const s32 y = 352;
  const u32 f = frame_counter;
  draw_area_all();
  tile(x, y, 96, 32, 0x102030u);
  mask_mode(1u);
  tile(x, y, 32, 32, ((f * 3u) & 0xFFu) | 0xC00000u);
  mask_mode(0u);
  tile(x + 16, y, 32, 32, (((f * 5u) & 0xFFu) << 8) | 0x000080u);
  mask_mode(2u);
  tile(x, y, 64, 32, (((f * 7u) & 0xFFu) << 16) | 0x00F000u);
  mask_mode(3u);
  tile(x + 56, y, 40, 16, ((f * 11u) & 0xFFu) | 0x8000F0u);
  mask_mode(2u);
  tile(x + 48, y, 48, 32, (((f * 13u) & 0xFFu) << 8) | 0xE00000u);
  mask_mode(0u);
}

// Per mode, four opaque stripes under two semi-transparent tiles of that mode (E1 bits 5-6).
__attribute__((noinline)) void semi_draw(void) {
  const s32 y = 432;
  const u32 f = frame_counter;
  draw_area_all();
  for (u32 mode = 0; mode < 4u; mode++) {
    const s32 x = 512 + (s32)(mode * 24u);
    for (u32 stripe = 0; stripe < 4u; stripe++) {
      const u32 r = (stripe * 80u + f * 3u) & 0xFFu;
      const u32 g = (255u - stripe * 70u - f * 5u) & 0xFFu;
      const u32 b = (stripe * 40u + f * 9u + 100u) & 0xFFu;
      tile(x, y + (s32)(stripe * 8u), 24, 8, r | (g << 8) | (b << 16));
    }
    GP0 = 0xE1000400u | (mode << 5);
    for (u32 half = 0; half < 2u; half++) {
      const u32 r = (half * 140u + mode * 30u + f * 7u) & 0xFFu;
      const u32 g = (half * 90u + 200u + f * 2u) & 0xFFu;
      const u32 b = (half * 60u + mode * 50u + f * 13u) & 0xFFu;
      GP0 = 0x62000000u | r | (g << 8) | (b << 16);
      GP0 = xy(x + (s32)(half * 12u), y);
      GP0 = xy(12, 32);
    }
    GP0 = 0xE1000400u;
  }
}

// An upload over a tile, a sprite sampling the upload, then a tile over part of the upload, all in one frame.
__attribute__((noinline)) void upload_mid_draw(void) {
  const s32 x = 512;
  const s32 y = 464;
  const u32 f = frame_counter;
  draw_area_all();
  tile(x, y, 96, 32, (((f * 3u) & 0xFFu) << 8) | 0x400040u);
  GP0 = 0xA0000000u;
  GP0 = xy(x, y);
  GP0 = (32u << 16) | 32u;
  for (u32 row = 0; row < 32u; row++) {
    for (u32 column = 0; column < 32u; column += 2u) {
      u32 pair = 0;
      for (u32 n = 0; n < 2u; n++) {
        const u32 c = column + n;
        const u32 texel = (1u + (c + f) % 31u) | (((row * 2u + f) & 31u) << 5) | (((c ^ row) & 31u) << 10);
        pair |= texel << (n * 16u);
      }
      GP0 = pair;
    }
  }
  sprite(x + 64, y, 0, CHECK_PAGE, (u32)(y - 256) << 8);
  tile(x + 16, y + 8, 32, 16, (((f * 7u) & 0xFFu) << 16) | 0x00E020u);
}

// A list sprite showing the state scene's cells on screen, as the last frame left them.
__attribute__((noinline)) void state_draw(void) {
  u32 *p = packet(6);
  p[1] = 0xE1000400u | CHECK_PAGE;
  p[2] = 0x65808080u;
  p[3] = xy(112, 80);
  p[4] = (384u - 256u) << 8;
  p[5] = xy(96, 16);
  p[6] = 0xE1000400u;
  link(p, 6, 5);
}

// One 4x4 cell of 96 at (512, 384) per frame, never cleared: what a state load must bring back.
__attribute__((noinline)) void state_cell_draw(void) {
  const u32 cell = (frame_counter - scene_start) % 96u;
  const u32 f = frame_counter;
  draw_area_all();
  tile(512 + (s32)(cell % 24u * 4u),
       384 + (s32)(cell / 24u * 4u),
       4,
       4,
       ((f * 5u) & 0xFFu) | (((f * 3u) & 0xFFu) << 8) | (((255u - f) & 0xFFu) << 16));
}

// GP0 C0 over the checked rect, every word through GPUREAD; an odd pixel count ends on a half-filled word.
static void read_back(s32 x, s32 y, u32 width, u32 height) {
  GP0 = 0xC0000000u;
  GP0 = xy(x, y);
  GP0 = (height << 16) | width;
  for (u32 i = 0; i < (width * height + 1u) / 2u; i++) {
    check_pixels[i] = GPUREAD;
  }
  check_rect[0] = (u32)x;
  check_rect[1] = (u32)y;
  check_rect[2] = width;
  check_rect[3] = height;
  check_frame = frame_counter;
}

static void clear_ot(void) {
  D6_MADR = (u32)&ot[buffer][OT_LENGTH - 1];
  D6_BCR = OT_LENGTH;
  D6_CHCR = 0x11000002u;
}

static void draw_env(void) {
  const u32 top = buffer * 256u;
  GP0 = 0xE3000000u | (top << 10);
  GP0 = 0xE4000000u | ((top + 239u) << 10) | 319u;
  GP0 = 0xE5000000u | (top << 11);
  GP0 = 0x02000000u;
  GP0 = top << 16;
  GP0 = (240u << 16) | 320u;
}

static void submit(void) {
  D2_MADR = (u32)&ot[buffer][OT_LENGTH - 1];
  D2_BCR = 0;
  D2_CHCR = 0x01000401u;
}

static void update(void) {
  if (requested_scene != NO_SCENE) {
    scene = requested_scene % SceneCount;
    requested_scene = NO_SCENE;
    scene_frames = 0;
    scene_start = frame_counter;
  } else if (++scene_frames >= SCENE_FRAMES && scene < CycledSceneCount) {
    scene = (scene + 1u) % CycledSceneCount;
    scene_frames = 0;
    scene_start = frame_counter;
  }
  // The turning square's scene alternates 2- and 3-field frames; the rest run at 2.
  frame_fields = scene == TurningSquare ? 2u + (frame_counter & 1u) : 2u;
  squares[0].angle += 1u;
  squares[0].x = 100 + (s32)(frame_counter % 120u);
  squares[0].y = 100;
  squares[0].color = 0x0040E0u;
  // The reused slot: every 12 frames a different object takes slot 1, far from where the last one was.
  if (frame_counter % 12u == 0u) {
    squares[1].x = 60 + (s32)(frame_counter * 37u % 200u);
    squares[1].y = 60 + (s32)(frame_counter * 53u % 120u);
    squares[1].color ^= 0x00FFFFu;
  }
  squares[1].angle += 2u;
  squares[1].x += 1;
}

void cstart(void) {
  GP1 = 0x00000000u;
  GP1 = 0x08000001u; // 320x240 NTSC 15-bit
  GP1 = 0x06C60260u;
  GP1 = 0x07040010u;
  GP1 = 0x04000002u;
  GP1 = 0x03000000u;
  GP0 = 0xE1000400u;
  DPCR = 0x08000800u | DPCR;
  squares[1].color = 0xE0E000u;
  divide_cases();
  bench_texture();
  for (;;) {
    ++frame_counter;
    buffer ^= 1u;
    cursor = pool[buffer];
    update();
    clear_ot();
    backdrop_draw();
    switch (scene) {
    case TurningSquare:
      square_draw(&squares[0]);
      break;
    case Drifter:
      drifter_draw();
      break;
    case ReusedSlot:
      square_draw(&squares[1]);
      break;
    case OverwrittenSquare:
      square_draw(&squares[0]);
      amend_draw();
      break;
    case LoopingOt:
      looping_ot_draw();
      break;
    case BenchField:
      bench_draw();
      break;
    case State:
      state_draw();
      break;
    default:
      break;
    }
    draw_env();
    submit();
    if (scene == MmioPort) {
      mmio_bar_draw();
    } else if (scene == BlockDmaPort) {
      dma_bar_draw();
    } else if (scene == Feedback) {
      feedback_draw();
      read_back(512, 256, 96, 32);
    } else if (scene == CopyDrawn) {
      copy_drawn_draw();
      read_back(512, 320, 96, 32);
    } else if (scene == ClutDrawn) {
      clut_drawn_draw();
      read_back(512, 400, 96, 32);
    } else if (scene == ReadDrawn) {
      read_drawn_draw();
      read_back(513, 289, 95, 31);
    } else if (scene == Mask) {
      mask_draw();
      read_back(512, 352, 96, 32);
    } else if (scene == Semi) {
      semi_draw();
      read_back(512, 432, 96, 32);
    } else if (scene == UploadMid) {
      upload_mid_draw();
      read_back(512, 464, 96, 32);
    } else if (scene == State) {
      state_cell_draw();
      read_back(512, 384, 96, 16);
    }
    for (frame_field = 0; frame_field < frame_fields; frame_field++) {
      vsync(0);
    }
    GP1 = 0x05000000u | ((buffer * 256u) << 10);
  }
}
