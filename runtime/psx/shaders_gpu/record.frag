#version 450
#extension GL_GOOGLE_include_directive : require
// Record rasterizer: one target pixel per fragment, by the console's rules; record_raster_setup.h sets up each op. A
// triangle's coverage and interpolants are the hardware's; a rect's pixels are worked out here.
// The target is a plane: the VRAM image or a display canvas, whose pixel p is VRAM-space pixel p + origin * scale.
// A crop canvas's UI quads (kMappingCropUi) map instead at the UI scale from the UI origin.
#include "record_op.glsl"
#include "record_colour.glsl"
// RECORD_OPAQUE: only ops that never discard (see its main).
// RECORD_LEAN: only triangles, sprites, line pixels and fills, texturing from VRAM alone (no read-back or outline
// text); the smaller shader keeps more pixels in flight, and RecordRasterizer runs every other op through the full one.
// RECORD_TRIANGLE, RECORD_SPRITE (with RECORD_LEAN): a lean shader for that kind of op alone.
// RECORD_SKY: Sky ops alone (present::SkyShade): a gradient and the sun along each pixel's view ray, under the record's
// cloud puffs, and below the horizon its sea (present::SkyScene), dithered to 15 bits.
// RECORD_FLAME: Flame ops alone (present::FlameShade): fire shaded from noise in its own space, added onto the target.
// RECORD_LAVA: Lava ops alone (present::LavaShade): lava shaded from noise that lies on its ground.
// RECORD_DEPTH_MARK: a depth group's or Model's mark, only the polygon's coverage and its moved-back depth (see main).
// Every other depth-tested draw tests and writes the 1/z record.vert interpolates, so it keeps early depth testing.

layout(location = 0) flat in uvec4 v_info;
layout(location = 1) noperspective in vec3 v_colour; // a triangle's colour interpolants, channel units times v_w
layout(location = 2) noperspective in vec2 v_uv;     // its texel interpolants
layout(location = 3) flat in uint v_texels;          // the texels it samples (RecordShape::texels)
layout(location = 4) flat in uvec4 v_op;     // its op's kOpFlags, kOpColour and kOpClut (record.vert)
layout(location = 5) flat in uvec4 v_window; // its op's texture window: kOpWindowXAnd, XAdd, YAnd, YAdd
layout(location = 6) flat in ivec4 v_sprite; // a sprite's texel base and place (record.vert)
layout(location = 7) noperspective in float v_w; // 1/z of a perspective-correct triangle, else 1
layout(location = 8) noperspective in float v_trueDepth; // a depth-tested triangle's 1/z without its sort bias
layout(location = 9) flat in uvec4 v_colourRG; // its colour's r and g words (record_colour.glsl)
layout(location = 10) flat in uvec4 v_colourB; // its b words, then its first pixel
layout(location = 0) out vec4 o_col;
layout(set = 2, binding = 0) uniform sampler2D u_target; // the target plane before this batch
#ifdef RECORD_FETCH
// The target pixel as the draws before this fragment left it, read in-pass (Metal framebuffer fetch): every earlier
// draw of the batch is already in it, so a draw over them needs neither a new batch nor the snapshot.
layout(input_attachment_index = 0, set = 2, binding = 10) uniform subpassInput u_targetNow;
#endif
layout(set = 2, binding = 1) uniform sampler2D u_vram;   // the VRAM image before this batch
layout(set = 2, binding = 2) uniform sampler2D u_readBack; // the read-back capture (RecordReadBack) or canvas
layout(set = 2, binding = 3) uniform sampler2D u_outlineFields;  // present::OutlineAtlas::fields, filtered
layout(set = 2, binding = 4) uniform sampler2D u_outlineIndices; // present::OutlineAtlas::indices
// The shadow map (RecordRasterPlan::shadow): each texel the nearest caster's 1/z from the light, 0 where none.
layout(set = 2, binding = 5) uniform sampler2D u_shadow;
layout(set = 2, binding = 6) uniform sampler2D u_replace; // present::TextureReplacements::Atlas
layout(std430, set = 2, binding = 7) readonly buffer Ops { uint ops[]; };
layout(std430, set = 2, binding = 8) readonly buffer Cluts { uint cluts[]; };
layout(std430, set = 2, binding = 9) readonly buffer Pixels { uint pixels[]; };
// plane: scale, origin x, origin y (native), the VRAM image's scale; ui: scale, origin x, origin y (UI pixels);
// outline: the atlas's field pixels a texel (0 for none); faces: each button slot's face colour, 0 for the CLUT's;
// fontPlaces: each outline font's first texel across VRAM and its atlas row; fontSizes: its width and height.
// A kOpShadow op's pixel: shadowView (focal, centre in VRAM, strength)
// gives its view position from its 1/z; shadowRows[i].xyz . view + shadowRows[i].w its view position from the light,
// whose x and y shadowMap (origin, texels a world unit) puts on the map.
layout(set = 3, binding = 0) uniform Params {
    ivec4 plane; ivec4 ui; ivec4 outline; ivec4 faces; ivec4 fontPlaces[kRecordOutlineFonts];
    ivec4 fontSizes[kRecordOutlineFonts];
    vec4 shadowView; vec4 shadowRows[3]; vec4 shadowMap; vec4 shadowFar; vec4 shadowBias;
    // A kOpSurface op's pixel (present::SurfaceScene): surfaceRows[i].xyz . ray is its view ray's world direction and
    // surfaceRows[i].w the eye; surfaceView focal, centre in VRAM, full shade; surfaceWaves amplitude, kx, kz, shift;
    // surfaceLight heading x and z, slope light, caustic fade pixels; surfaceOrigin the caustic's x and z and its tile;
    // surfaceRippleShape k, speed, decay and trail; surfaceRipples each one's x, z, age and amplitude.
    vec4 surfaceRows[3]; vec4 surfaceView; vec4 surfaceWaves[3]; vec4 surfaceLight; vec4 surfaceOrigin;
    vec4 surfaceRippleShape; vec4 surfaceRipples[kRecordSurfaceRipples];
    // Sky ops' clouds (present::SkyScene): each puff's base centre's x and z, heading and kind (0 for none), and its
    // slot's base height, height, width over height and seed;
    // skySea the sea's near and deep colours with where the deep one starts and is whole,
    // then where it is all horizon (0: no sea), the glint's strength and sharpness; skyWaves each wave's numbers along
    // x and z, slope and phase; skyBins[i] the puffs, a bit each, screen column i (xy) and row i (zw) can show.
    vec4 skyPuffs[kRecordSkyPuffs]; vec4 skySlots[kRecordSkyPuffs]; vec4 skySea[3]; vec4 skyWaves[kRecordSkyWaves];
    uvec4 skyBins[kRecordSkyBins];
} params;

uint op;
int S;  // target pixels per native pixel of this fragment's mapping
int Sv; // the VRAM image's

uint word(uint index) { return ops[op * kRecordOpWords + index]; }

uint halfword(vec2 rg) { return uint(rg.r * 255.0 + 0.5) | (uint(rg.g * 255.0 + 0.5) << 8); }
uint fetch(ivec2 p) { return halfword(texelFetch(u_vram, p, 0).rg); }

uint clutEntry(uint index) { return (cluts[index >> 1] >> ((index & 1u) * 16u)) & 0xFFFFu; }
uint poolPixel(uint index) { return (pixels[index >> 1] >> ((index & 1u) * 16u)) & 0xFFFFu; }

// Floor modulo; GLSL leaves % of a negative operand undefined.
int wrap(int value, int range) {
    int q = value >= 0 ? value / range : -((range - 1 - value) / range);
    return value - q * range;
}

// The texel column across VRAM at the op's mode and the VRAM row, after the texture window (psx-spx GP0(E2h)).
uint windowedU(uint u) { return (u & v_window.x) + v_window.y; }
uint windowedV(uint v) { return (v & v_window.z) + v_window.w; }

// The texel at (u, v) (psx-spx GPU "Texture Page" and "CLUT"): a 4-bit or 8-bit one is an index into the CLUT,
// read from its halfword low bits first; a 15-bit one is the pixel. `fu`/`fv` (1/256 texel) pick the target pixel
// inside the texel's scaled block, so a block drawn or copied at scale shows its detail; an uploaded block is uniform
// and reads as at 1x.
uint texel(uint u, uint v, uint fu, uint fv, uint flags) {
    uint tm = (flags >> kOpTexModeShift) & 3u;
    uint uext = windowedU(u);
    uint k = 2u - tm;
    int fx = int((uext >> k) & uint(kVramWidth - 1));
    int fy = int(windowedV(v) & uint(kVramHeight - 1));
    int sx = int(((((uext & ((1u << k) - 1u)) << 8) | fu) * uint(Sv)) >> (8u + k));
    int sy = int((fv * uint(Sv)) >> 8);
    uint t = fetch(ivec2(fx * Sv + sx, fy * Sv + sy));
    if (tm == 0u) {
        t = clutEntry(v_op.z + ((t >> ((uext & 3u) * 4u)) & 0xFu));
    } else if (tm == 1u) {
        t = clutEntry(v_op.z + ((t >> ((uext & 1u) * 8u)) & 0xFFu));
    }
    return t;
}

// The captured pixel at fragment p moved by the op's offset, its 5-bit channels weighed into a CLUT index. A canvas
// pixel is the 15-bit texel itself, its buffer's columns taken from the VRAM image, which always holds them.
uint readBackTexel(ivec2 p, uint flags) {
    ivec2 at = p + ivec2(int(word(kOpReadBackX)), int(word(kOpReadBackY))) * S;
    if ((flags & kOpCanvasTexels) != 0u) {
        uint columns = word(kOpCanvasColumns);
        if (at.x >= int(columns & 0xFFFFu) * S && at.x < int(columns >> 16) * S) {
            uint origin = word(kOpCanvasOrigin);
            return fetch(at + ivec2(int(origin << 16) >> 16, int(origin >> 16)) * S);
        }
        return halfword(texelFetch(u_readBack, at, 0).rg);
    }
    uint t = halfword(texelFetch(u_readBack, at, 0).rg);
    uint w = word(kOpReadBackWeights);
    uint index = ((t & 0x1Fu) * (w & 0xFFu) + ((t >> 5) & 0x1Fu) * ((w >> 8) & 0xFFu) +
                  ((t >> 10) & 0x1Fu) * ((w >> 16) & 0xFFu)) >> (w >> 24);
    return clutEntry(v_op.z + (index & 0xFFu));
}

// A Recolour op's map of the pixel `t` (present::Recolour): each 5-bit channel a weighed sum of t's, the mask bit kept.
uint recoloured(uint t) {
    uvec3 c = uvec3(t & 0x1Fu, (t >> 5) & 0x1Fu, (t >> 10) & 0x1Fu);
    uint shift = word(kRecolourShift);
    uvec3 mapped;
    for (uint i = 0u; i < 3u; i++) {
        uvec3 w = uvec3(word(kRecolourWeights + i * 3u), word(kRecolourWeights + i * 3u + 1u),
                        word(kRecolourWeights + i * 3u + 2u));
        mapped[i] = min((c.x * w.x + c.y * w.y + c.z * w.z) >> shift, 31u);
    }
    return (t & 0x8000u) | mapped.x | (mapped.y << 5) | (mapped.z << 10);
}

ivec2 unpackHalves(uint word) { return ivec2(int(word << 16) >> 16, int(word) >> 16); }

// An image pixel's 15-bit colour, its rounding spread over 4x4 screen pixels so a soft shade does not band.
uint spreadColour(vec3 colour) {
    const uint kOrder[16] = uint[16](0u, 8u, 2u, 10u, 12u, 4u, 14u, 6u, 3u, 11u, 1u, 9u, 15u, 7u, 13u, 5u);
    uvec2 p = uvec2(gl_FragCoord.xy) & 3u;
    uvec3 c = min(uvec3(colour * 31.0 + (float(kOrder[p.y * 4u + p.x]) + 0.5) / 16.0), uvec3(31u));
    return c.r | (c.g << 5) | (c.b << 10);
}

// A texture pack's pixel: its alpha is one of present::PackSource's values.
uint packTexel(vec4 art, uint guest, out bool covered) {
    int alpha = int(art.a * 255.0 + 0.5);
    if (alpha > 32 && alpha <= 100) {
        covered = guest != 0u;
        return guest;
    }
    covered = alpha > 100;
    bool blends = alpha <= 195 || (alpha <= 237 && (guest & 0x8000u) != 0u);
    return spreadColour(art.rgb) | (blends ? 0x8000u : 0u);
}

// A kOpReplace op's texel at (u, v) + (fu, fv) / 256 from the replacement atlas, its STP bit the art's
// (kOpReplaceSemiTransparent) or the guest texel's, or for indexed art the live CLUT's entry at the art's index;
// covered is false where the art is transparent.
uint replaceTexel(uint u, uint v, uint fu, uint fv, uint flags, out bool covered) {
    ivec2 first = unpackHalves(word(kOpReplaceTexel));
    uint scaleWord = word(kOpReplaceScale);
    int scale = int(scaleWord & uint(kOpReplaceIndexed - 1));
    ivec2 local = clamp(ivec2(int(windowedU(u)), int(windowedV(v))) - first, ivec2(0),
                        unpackHalves(word(kOpReplaceSize)) - 1);
    ivec2 at = unpackHalves(word(kOpReplaceAtlas)) + local * scale + (ivec2(uvec2(fu, fv)) * scale >> 8);
    vec4 art = texelFetch(u_replace, at, 0);
    if ((scaleWord & uint(kOpReplacePack)) != 0u) {
        return packTexel(art, texel(u, v, fu, fv, flags), covered);
    }
    covered = art.a >= 0.5;
    if ((scaleWord & uint(kOpReplaceIndexed)) != 0u) {
        uint entry = clutEntry(v_op.z + uint(art.r * 255.0 + 0.5));
        covered = covered && entry != 0u;
        return entry;
    }
    uvec3 c = uvec3(art.rgb * 31.0 + 0.5);
    uint stp = (scaleWord & uint(kOpReplaceSemiTransparent)) != 0u ? 0x8000u : texel(u, v, fu, fv, flags) & 0x8000u;
    return stp | c.r | (c.g << 5) | (c.b << 10);
}

uint packGrey(uint level) { return level | (level << 5) | (level << 10); }

float median(vec3 d) { return max(min(d.r, d.g), min(max(d.r, d.g), d.b)); }

// outline_text.h kLetteringSlot.
const uint kLetteringSlot = 255u;
const uint kKeyCapSlot = 254u;
const uint kPackSlot = 253u;
const uint kPackInk = 30u | (30u << 5) | (30u << 10); // the packs' white; the game's letter ink may be a dull grey
const uint kPackAccent = 28u | (6u << 5) | (8u << 10); // prompt_art.h, in 15 bits

// A keyboard key's texel (outline_text.h kKeyCapSlot) `down` its cap, in port-assets' cap.svg colours; `stp` the
// semi-transparency bit of the button it stands for.
uint keyCapTexel(vec3 distance, float down, uint stp) {
    if (distance.r >= 0.5) {
        return stp | packGrey(2u);
    }
    if (distance.g >= 0.5) {
        return stp | packGrey(down < 0.3 ? 31u : uint(mix(30.0, 26.0, down) + 0.5));
    }
    return distance.b >= 0.5 ? stp | packGrey(7u) : 0u;
}

// A word glyph's fill `shade` of the way down its letter: its run of fill indices (OutlineLettering),
// first << 4 | count, blended.
uint letteringFill(float shade, uint run) {
    int first = int(run >> 4);
    int count = int(run & 15u);
    float k = clamp(shade, 0.0, 1.0) * float(max(count - 1, 0));
    int low = min(int(k), max(count - 2, 0));
    float f = clamp(k - float(low), 0.0, 1.0);
    uint a = clutEntry(v_op.z + uint(first + low));
    uint b = clutEntry(v_op.z + uint(first + min(low + 1, count - 1)));
    vec3 ca = vec3(uvec3(a, a >> 5, a >> 10) & 0x1Fu);
    vec3 cb = vec3(uvec3(b, b >> 5, b >> 10) & 0x1Fu);
    uvec3 c = uvec3(mix(ca, cb, f) + 0.5);
    return (a & 0x8000u) | c.r | (c.g << 5) | (c.b << 10);
}

// The glyph texel at (u, v) + (fu, fv) / 256 from the outline atlas: inside the glyph's field the CLUT index of the
// bitmap glyph's row, inside its shadow's the shadow's, else transparent (a word glyph: its shaded letters inside
// their rim); where the font names no glyph, VRAM's.
uint outlineTexel(uint u, uint v, uint fu, uint fv, uint flags) {
    uint font = v_op.y >> kOpColourFontShift;
    ivec4 place = params.fontPlaces[font];
    ivec2 at = ivec2(int(windowedU(u)), int(windowedV(v))) - place.xy;
    ivec2 size = params.fontSizes[font].xy;
    if (at.x < 0 || at.y < 0 || at.x >= size.x || at.y >= size.y) {
        return texel(u, v, fu, fv, flags);
    }
    at.y += place.z;
    vec4 indices = texelFetch(u_outlineIndices, ivec2(at.x * 2, at.y), 0);
    if (indices.a < 0.5) {
        return texel(u, v, fu, fv, flags);
    }
    // The texel's top-left in its glyph's packed tile.
    uvec4 tile = uvec4(texelFetch(u_outlineIndices, ivec2(at.x * 2 + 1, at.y), 0) * 255.0 + 0.5);
    vec2 field = vec2(tile.r | (tile.g << 8), tile.b | (tile.a << 8)) + vec2(fu, fv) / 256.0 * float(params.outline.x);
    vec4 distance = texture(u_outlineFields, field / vec2(textureSize(u_outlineFields, 0)));
    if (uint(indices.b * 255.0 + 0.5) == kLetteringSlot) {
        if (distance.r >= 0.5) {
            return letteringFill(distance.b, uint(indices.r * 255.0 + 0.5));
        }
        return distance.g >= 0.5 ? clutEntry(v_op.z + uint(indices.g * 255.0 + 0.5)) : 0u;
    }
    if (uint(indices.b * 255.0 + 0.5) == kKeyCapSlot) {
        return keyCapTexel(distance.rgb, indices.g, clutEntry(v_op.z + uint(indices.r * 255.0 + 0.5)) & 0x8000u);
    }
    if (uint(indices.b * 255.0 + 0.5) == kPackSlot) {
        uint ink = clutEntry(v_op.z + uint(indices.r * 255.0 + 0.5));
        if (distance.g >= 0.5) {
            return (ink & 0x8000u) | kPackAccent;
        }
        if (distance.r >= 0.5) {
            uint slot = uint(indices.g * 255.0 + 0.5);
            return slot > 0u && params.faces[slot - 1u] != 0 ? (ink & 0x8000u) | uint(params.faces[slot - 1u])
                                                              : (ink & 0x8000u) | kPackInk;
        }
        return distance.b >= 0.5 ? (ink & 0x8000u) | 0x0421u : 0u;
    }
    uint index;
    if (median(distance.rgb) >= 0.5) {
        index = uint(indices.r * 255.0 + 0.5);
        uint slot = uint(indices.b * 255.0 + 0.5);
        if (slot > 0u && params.faces[slot - 1u] != 0) {
            return (clutEntry(v_op.z + index) & 0x8000u) | uint(params.faces[slot - 1u]);
        }
    } else if (distance.a >= 0.5) {
        index = uint(indices.g * 255.0 + 0.5);
        if (index == 0u) {
            // The letters of a pad button without a shadow: dark, with the ink's mask bit.
            return (clutEntry(v_op.z + uint(indices.r * 255.0 + 0.5)) & 0x8000u) | 0x0421u;
        }
    } else {
        return 0u;
    }
    return clutEntry(v_op.z + index);
}

// Colour as whole channel values 0..255 in floats. Each step below is exact: the products stay under 2^24 and every
// scale is a power of two, so these are the console's integer shifts and clamps bit for bit.
uint packChannels(uvec3 c) { return c.r | (c.g << 5) | (c.b << 10); }

uint pack(vec3 rgb) { return 0x8000u | packChannels(uvec3(rgb * 0.125)); }

// The gouraud colour at this pixel: the whole part of the console's sum here, else of each interpolant; clamped.
vec3 gouraud() {
    if ((v_colourB.y & kColourSummed) == 0u) {
        return clamp(floor(v_colour / v_w), vec3(0.0), vec3(255.0));
    }
    ivec2 d = ivec2(gl_FragCoord.xy) - ivec2(v_colourB.zw);
    ivec3 sum = ivec3(colourAt(v_colourRG.xy, d), colourAt(v_colourRG.zw, d), colourAt(v_colourB.xy, d));
    return vec3(clamp(sum >> 12, ivec3(0), ivec3(255)));
}

vec3 flatColour(uint colour) { return vec3(uvec3(colour, colour >> 8, colour >> 16) & 0xFFu); }

// psx-spx GPU "Texture Blending": each 5-bit texel channel times the colour / 128, at most 31.
uint modulate(uint t, vec3 rgb) {
    vec3 t5 = vec3((uvec3(t) >> uvec3(0u, 5u, 10u)) & 0x1Fu);
    return (t & 0x8000u) | packChannels(uvec3(min(t5 * rgb * (1.0 / 128.0), vec3(31.0))));
}

// Semi-transparency (psx-spx GPU "Semi-Transparency"): each 5-bit channel B/2+F/2, B+F, B-F or B+F/4 by `mode`,
// clamped to 0..31; bit 15 stays the foreground's.
uint blend(uint f, uint bg, uint mode) {
    ivec3 F = ivec3((uvec3(f) >> uvec3(0u, 5u, 10u)) & 0x1Fu);
    ivec3 B = ivec3((uvec3(bg) >> uvec3(0u, 5u, 10u)) & 0x1Fu);
    ivec3 c = mode == 0u ? (B + F) >> 1 : mode == 1u ? B + F : mode == 2u ? B - F : B + (F >> 2);
    return (f & 0x8000u) | packChannels(uvec3(clamp(c, ivec3(0), ivec3(31))));
}

#ifndef RECORD_LEAN
// The surface's swell at world (x, z): its rise (toward -Y) in x and its slope along the light heading in y.
vec2 swell(vec2 xz) {
    vec2 out_ = vec2(0.0);
    for (int n = 0; n < 3; ++n) {
        vec4 wave = params.surfaceWaves[n];
        float phase = wave.y * xz.x + wave.z * xz.y - wave.w;
        out_.x += wave.x * sin(phase);
        out_.y += wave.x * cos(phase) * (wave.y * params.surfaceLight.x + wave.z * params.surfaceLight.y);
    }
    // Each ripple's rings behind its front, damped with its age and with the distance behind the front.
    vec4 shape = params.surfaceRippleShape;
    for (int n = 0; n < kRecordSurfaceRipples; ++n) {
        vec4 ripple = params.surfaceRipples[n];
        vec2 off = xz - ripple.xy;
        float r = length(off);
        float s = shape.y * ripple.z - r;
        if (ripple.w == 0.0 || s <= 0.0 || r <= 0.0) {
            continue;
        }
        float a = ripple.w * exp(-shape.z * ripple.z - shape.w * s);
        out_.x += a * sin(shape.x * s);
        // d/dx of s is -x / r.
        out_.y -= a * shape.x * cos(shape.x * s) * dot(off / r, params.surfaceLight.xy);
    }
    return out_;
}

// `t` modulated by `rgb` over `under` as the op draws it: blended where semi-transparent and the texel's bit 15 is set.
uint over(uint t, vec3 rgb, uint under, uint flags) {
    uint f = modulate(t, min(rgb, vec3(255.0)));
    return (flags & kOpSemi) != 0u && (f & 0x8000u) != 0u ? blend(f, under, (flags >> kOpBlendShift) & 3u) : f;
}

// A kOpSurface triangle's pixel at VRAM-space target pixel `p` over `dst`, its own texel at (u, v) + (fu, fv) / 256
// and its shade `rgb`: where its view ray meets its swelled plane, the shade lit by the swell's slope, its own texel
// at its own share and the caustic tile, repeating on the world's x and z, at its caustic share as far as the tile
// spans enough pixels. 0xFFFFFFFF where neither texel draws.
uint surface(ivec2 p, uint u, uint v, uint fu, uint fv, uint flags, vec3 rgb, uint dst) {
    vec4 view = params.surfaceView;
    vec2 screen = (vec2(p) + 0.5) / float(S) - view.yz;
    vec3 ray = vec3(screen / view.x, 1.0);
    vec3 d = vec3(dot(params.surfaceRows[0].xyz, ray), dot(params.surfaceRows[1].xyz, ray),
                  dot(params.surfaceRows[2].xyz, ray));
    vec3 eye = vec3(params.surfaceRows[0].w, params.surfaceRows[1].w, params.surfaceRows[2].w);
    // The plane: world Y = height + slope . (x, z).
    float height = uintBitsToFloat(word(kOpSurfaceHeight));
    vec2 slope = vec2(uintBitsToFloat(word(kOpSurfaceSlopeX)), uintBitsToFloat(word(kOpSurfaceSlopeZ)));
    float ownShare = uintBitsToFloat(word(kOpSurfaceOwn));
    float causticShare = uintBitsToFloat(word(kOpSurfaceCaustic));
    float pin = clamp((rgb.r + rgb.g + rgb.b) / (3.0 * view.w), 0.0, 1.0);
    float light = 1.0;
    float fade = 0.0;
    vec2 xz = vec2(0.0);
    // Along the ray, t is the view depth; a ray near level with the plane takes no swell or caustic.
    float across = d.y - dot(slope, d.xz);
    float level = height + dot(slope, eye.xz) - eye.y;
    float t = abs(across) > 1.0e-4 ? level / across : -1.0;
    if (t > 0.0) {
        xz = eye.xz + d.xz * t;
        // One step toward the swelled surface along the ray.
        t = (level - swell(xz).x * pin) / across;
        if (t > 0.0) {
            xz = eye.xz + d.xz * t;
            light = 1.0 + params.surfaceLight.z * swell(xz).y;
            float pixels = params.surfaceOrigin.z * view.x / t;
            fade = causticShare > 0.0 ? clamp((pixels - params.surfaceLight.w) / params.surfaceLight.w, 0.0, 1.0) : 0.0;
        }
    }
    vec3 lit = rgb * light;
    uint result = dst;
    bool drawn = false;
    uint own = texel(u, v, fu, fv, flags);
    if (own != 0u) {
        result = over(own, lit * (ownShare + causticShare * (1.0 - fade)), result, flags);
        drawn = true;
    }
    if (fade > 0.0) {
        vec4 tile = vec4((uvec4(word(kOpSurfaceTile)) >> uvec4(0u, 8u, 16u, 24u)) & 0xFFu);
        vec2 f = fract((xz - params.surfaceOrigin.xy) / params.surfaceOrigin.z);
        vec2 at = tile.xy + f * (tile.zw - tile.xy);
        vec2 whole = floor(at);
        uint caustic = texel(uint(whole.x) & 0xFFu, uint(whole.y) & 0xFFu, min(uint((at.x - whole.x) * 256.0), 255u),
                             min(uint((at.y - whole.y) * 256.0), 255u), flags);
        if (caustic != 0u) {
            result = over(caustic, lit * (causticShare * fade), result, flags);
            drawn = true;
        }
    }
    return drawn ? result : 0xFFFFFFFFu;
}
#endif

#ifdef RECORD_DEPTH_MARK
// The view units the triangle's written depth lies back by (RecordShape::param).
float depthBack() { return uintBitsToFloat(v_info.y); }
#endif

// The native pixel of VRAM-space target pixel `p`: integer floor division (a float divide is inexact at S = 3),
// biased because a canvas reaches left of VRAM.
ivec2 native(ivec2 p) { return (p + kVramWidth * S) / S - kVramWidth; }

void write(uint value) {
    o_col = vec4(float(value & 0xFFu) / 255.0, float((value >> 8) & 0xFFu) / 255.0, 0.0, 1.0);
}

const float kBayer[16] = float[](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0, 13.0, 5.0);

#ifndef RECORD_SKY

// The steepest slope from the light the bias follows.
const float kSlopeCap = 4.0;

// `fore` at VRAM-space target pixel `p` of a kOpShadow triangle, darkened by the part of a 3x3 texel patch around it
// on the shadow map whose casters stand nearer the light; dithered to 15 bits.
uint shadowed(uint fore, ivec2 p, uint flags) {
    float inverse = v_trueDepth;
    float z = inverse > 0.0 ? 1.0 / inverse : 1.0;
    vec2 screen = (vec2(p) + 0.5) / float(params.plane.x) - params.shadowView.yz;
    vec3 view = vec3(screen / params.shadowView.x * z, z);
    vec3 light = vec3(dot(params.shadowRows[0].xyz, view) + params.shadowRows[0].w,
                      dot(params.shadowRows[1].xyz, view) + params.shadowRows[1].w,
                      dot(params.shadowRows[2].xyz, view) + params.shadowRows[2].w);
    // The receiver's depth along the light across the map, from its neighbours' pixels.
    vec3 across = dFdx(light);
    vec3 down = dFdy(light);
    if (inverse <= 0.0 || light.z <= 1.0 - params.shadowMap.w) {
        return fore;
    }
    float det = across.x * down.y - across.y * down.x;
    vec2 slope = abs(det) > 1.0e-9 ? vec2(across.z * down.y - down.z * across.y, down.z * across.x - across.z * down.x) / det
                                    : vec2(kSlopeCap);
    float tilt = min(abs(slope.x) + abs(slope.y), kSlopeCap);
    float grazing = params.shadowBias.z;
    float taken = grazing > 0.0 && (flags & kOpStanding) == 0u ? 1.0 - smoothstep(0.5 * grazing, grazing, length(slope)) : 1.0;
    // The near cascade where the filter's footprint lies inside it, else the far one below it.
    ivec2 half_ = ivec2(textureSize(u_shadow, 0).x, int(params.shadowFar.w));
    vec2 place = (light.xy - params.shadowMap.xy) * params.shadowMap.z;
    float texels = params.shadowMap.z;
    if (any(lessThan(place, vec2(3.0))) || any(greaterThanEqual(place, vec2(half_) - 3.0))) {
        place = (light.xy - params.shadowFar.xy) * params.shadowFar.z + vec2(0.0, params.shadowFar.w);
        texels = params.shadowFar.z;
    }
    // A receiver's own surface is no caster of itself: a share of its depth, and the depth a surface gains across the
    // texels the filter reads.
    float receiver =
        light.z - max(params.shadowBias.x * light.z, params.shadowBias.w) - params.shadowBias.y * tilt / texels;
    ivec2 size = textureSize(u_shadow, 0);
    vec2 grid = place - 0.5;
    ivec2 centre = ivec2(floor(grid));
    vec2 f = grid - vec2(centre);
    // A 3x3 texel box filter slid by the fraction: the share of it whose casters stand nearer the light.
    float wx[4] = float[](1.0 - f.x, 1.0, 1.0, f.x);
    float wy[4] = float[](1.0 - f.y, 1.0, 1.0, f.y);
    float covered = 0.0;
    for (int y = 0; y < 4; y++) {
        for (int x = 0; x < 4; x++) {
            ivec2 at = centre + ivec2(x - 1, y - 1);
            if (all(greaterThanEqual(at, ivec2(0))) && all(lessThan(at, size)) &&
                texelFetch(u_shadow, at, 0).r < receiver) {
                covered += wx[x] * wy[y];
            }
        }
    }
    covered /= 3.0;
    if (covered * taken == 0.0) {
        return fore;
    }
    float keep = 1.0 - params.shadowView.w * taken * covered / 3.0;
    vec3 c = vec3(uvec3(fore, fore >> 5, fore >> 10) & 0x1Fu) * keep;
    ivec2 t = ivec2(gl_FragCoord.xy);
    uvec3 d = uvec3(min(floor(c + (kBayer[(t.y & 3) * 4 + (t.x & 3)] + 0.5) / 16.0), vec3(31.0)));
    return (fore & 0x8000u) | d.r | (d.g << 5) | (d.b << 10);
}
#endif

#if defined(RECORD_SKY)
float skyWord(uint index) { return uintBitsToFloat(word(index)); }
vec3 skyVector(uint index) { return vec3(skyWord(index), skyWord(index + 1u), skyWord(index + 2u)); }
vec3 skyColour(uint index) { return flatColour(word(index)); }

// A puff's lobes in its own frame (x along it, y up from its flat base, z across), in units of its height.
// The base's density rises from zero over this share of the height, so it reads soft, not cut.
const float kPuffBaseRise = 0.06;
// The lobes a puff takes; an altocumulus's cloudlets, its share of them each. Optical depth across a lobe's diameter,
// a cumulus's and the thinner altocumulus's, and how far the altocumulus fades into the sky behind it.
const int kCumulusLobes = 28;
const int kAltocumulusCloudlets = 2;
const float kCumulusDensity = 9.0;
const float kAltocumulusDensity = 5.0;
const float kAltocumulusHaze = 0.2;

float seedHash(float seed, float salt) { return fract(sin(seed * 12.9898 + salt * 78.233) * 43758.5453); }

// Puff i's kind (present::SkyScene::Kind).
int puffKind(int i) { return int(params.skyPuffs[i].w); }

// A cumulus a wide, seed s, of `count` lobes, its crown `lift` of its height: a base row of lobes its flat base cuts, under a crown of lobes of many sizes beneath a
// billowing top: two seeded towers, each its own place, height and spread, over a seeded shoulder.
float cumulusTop(float a, float s, float x) {
    float first = (seedHash(s, 91.0) - 0.5) * 0.6 * a;
    float second = first + (seedHash(s, 92.0) > 0.5 ? 1.0 : -1.0) * (0.2 + 0.25 * seedHash(s, 93.0)) * a;
    float spread = (0.18 + 0.2 * seedHash(s, 94.0)) * a;
    float towers = max((0.75 + 0.25 * seedHash(s, 95.0)) * exp(-pow((x - first) / spread, 2.0)),
                       (0.4 + 0.4 * seedHash(s, 96.0)) * exp(-pow((x - second) / (0.8 * spread), 2.0)));
    float shoulder = (0.3 + 0.15 * seedHash(s, 97.0)) * (1.0 - pow(2.0 * x / a, 4.0));
    return max(towers, shoulder);
}
vec4 cumulusLobe(float a, float s, int j, int count, float lift) {
    float salt = float(j) * 4.0;
    float h0 = seedHash(s, salt + 1.0);
    float h1 = seedHash(s, salt + 2.0);
    float h2 = seedHash(s, salt + 3.0);
    float halfWidth = 0.5 * a;
    int bases = clamp(int(ceil(a / 0.3)), 3, count / 2);
    if (j < bases) {
        float x = mix(-halfWidth + 0.25, halfWidth - 0.25, (float(j) + 0.5 + (h0 - 0.5) * 0.6) / float(bases));
        float r = 0.18 + 0.1 * h1;
        return vec4(x, 0.6 * r, (h2 - 0.5) * 0.3, r);
    }
    float x = (h0 - 0.5) * (a - 0.3);
    float top = lift * cumulusTop(a, s, x) * (0.85 + 0.15 * seedHash(s, salt + 4.0));
    float r = mix(0.12, 0.3, h1) * (0.6 + 0.5 * top);
    // Most crown lobes reach the top; the rest fill the tower under it.
    float y = mix(0.6 * r, max(0.6 * r, top - r), sqrt(seedHash(s, salt + 5.0)));
    return vec4(x, y, (h2 - 0.5) * 0.6 * top, r);
}

// An altocumulus a wide, seed s: small flat cumulus side by side across it, each its own seeded place, height and
// size, its crown low.
const float kCloudletWidth = 1.8;
const float kCloudletLift = 0.75;
vec4 altocumulusLobe(float a, float s, int j) {
    int per = kCumulusLobes / kAltocumulusCloudlets;
    float cloudlet = float(j / per);
    float cs = s + 31.0 * cloudlet;
    float slot = a / float(kAltocumulusCloudlets);
    float centre = ((cloudlet + 0.5) / float(kAltocumulusCloudlets) - 0.5) * a + (seedHash(cs, 102.0) - 0.5) * 0.25 * slot;
    float underside = 0.05 + 0.4 * seedHash(cs, 103.0);
    // The cloudlet's units: its width over kCloudletWidth, the same along, up and across.
    float unit = slot * (0.6 + 0.5 * seedHash(cs, 104.0)) / kCloudletWidth;
    vec4 lobe = cumulusLobe(kCloudletWidth, cs, j % per, per, kCloudletLift) * unit;
    return vec4(centre + lobe.x, underside + lobe.y, lobe.z, lobe.w);
}

// The lobes of the puff a ray is meeting, made once a puff (puffHit).
vec4 lobes[kCumulusLobes];

// The density puff i rises to at form height y over its base; densityAlong integrates it over a ray segment from y0
// to y1 of length `span`.
float riseIntegral(float y) {
    return y <= 0.0 ? 0.0 : (y < kPuffBaseRise ? y * y / (2.0 * kPuffBaseRise) : y - 0.5 * kPuffBaseRise);
}
float densityAlong(float y0, float y1, float span) {
    if (abs(y1 - y0) < 1e-3) {
        return span * clamp(y0 / kPuffBaseRise, 0.0, 1.0);
    }
    return span * (riseIntegral(y1) - riseIntegral(y0)) / (y1 - y0);
}

// The optical depth a ray from form point e along unit form direction v meets in puff i past t = 0: the deepest
// lobe's and a share of the rest, so overlaps do not count twice; each lobe dense to near its rim. Its first entry
// in `entry` (-1 for none).
float puffDepth(int i, vec3 e, vec3 v, out float entry) {
    float deepest = 0.0;
    float sum = 0.0;
    entry = -1.0;
    for (int j = 0; j < kCumulusLobes; j++) {
        vec4 lobe = lobes[j];
        vec3 oc = e - lobe.xyz;
        float closest = -dot(oc, v);
        vec3 apartVector = oc + v * closest;
        float apart2 = dot(apartVector, apartVector);
        float r2 = lobe.w * lobe.w;
        if (apart2 >= r2) {
            continue;
        }
        float chord = sqrt(r2 - apart2);
        float t0 = max(closest - chord, 0.0);
        float t1 = closest + chord;
        float y0 = e.y + v.y * t0;
        float y1 = e.y + v.y * t1;
        if ((y0 < 0.0 && y1 < 0.0) || t1 <= 0.0) {
            continue;
        }
        if (y0 < 0.0) {
            t0 += (t1 - t0) * (-y0) / (y1 - y0);
            y0 = 0.0;
        } else if (y1 < 0.0) {
            t1 = t0 + (t1 - t0) * y0 / (y0 - y1);
            y1 = 0.0;
        }
        if (t1 <= t0) {
            continue;
        }
        float rim = smoothstep(0.0, 0.3, chord / lobe.w);
        float depth = rim * densityAlong(y0, y1, t1 - t0) / (2.0 * lobe.w);
        deepest = max(deepest, depth);
        sum += depth;
        entry = entry < 0.0 ? t0 : min(entry, t0);
    }
    return (puffKind(i) == kRecordSkyCumulus ? kCumulusDensity : kAltocumulusDensity) * (deepest + 0.35 * (sum - deepest));
}

// Puff i's frame: sky-space vector w in form axes, and back.
vec3 toForm(int i, vec3 w) {
    float heading = params.skyPuffs[i].z;
    vec3 axis = vec3(cos(heading), 0.0, sin(heading));
    vec3 across = vec3(-axis.z, 0.0, axis.x);
    return vec3(dot(w, axis), w.y, dot(w, across));
}
vec3 fromForm(int i, vec3 w) {
    float heading = params.skyPuffs[i].z;
    vec3 axis = vec3(cos(heading), 0.0, sin(heading));
    vec3 across = vec3(-axis.z, 0.0, axis.x);
    return axis * w.x + vec3(0.0, w.y, 0.0) + across * w.z;
}

// What a view ray meets of puff i: its entry distance (sky units), its opacity, the light reaching the entry point
// from the sun through the puff, how far up the puff that point is (0 at the base, 1 at the top) and its normal.
struct PuffHit { float t; float alpha; float sunLight; float height; vec3 normal; float haze; };

PuffHit puffHit(int i, vec3 eye, vec3 d, vec3 sun) {
    PuffHit hit = PuffHit(-1.0, 0.0, 1.0, 1.0, vec3(0.0, 1.0, 0.0), 0.0);
    vec4 shape = params.skySlots[i];
    vec3 base = vec3(params.skyPuffs[i].x, shape.x, params.skyPuffs[i].y);
    vec3 e = toForm(i, eye - base) / shape.y;
    vec3 v = toForm(i, d);
    bool cumulus = puffKind(i) == kRecordSkyCumulus;
    // The sphere bounding the puff's lobes, about the middle of its height.
    float boundRadius = length(vec2(0.5 * shape.z, 0.5)) + float(kRecordSkyPuffRim) / 100.0;
    vec3 bound = vec3(0.0, 0.5, 0.0) - e;
    float tb = dot(bound, v);
    if (tb <= 0.0 || dot(bound, bound) - tb * tb > boundRadius * boundRadius) {
        return hit;
    }
    float entry;
    for (int j = 0; j < kCumulusLobes; j++) {
        lobes[j] = cumulus ? cumulusLobe(shape.z, shape.w, j, kCumulusLobes, 1.0) : altocumulusLobe(shape.z, shape.w, j);
    }
    float depth = puffDepth(i, e, v, entry);
    if (entry < 0.0) {
        return hit;
    }
    hit.t = entry * shape.y;
    hit.alpha = 1.0 - exp(-depth);
    hit.haze = cumulus ? 0.0 : kAltocumulusHaze;
    vec3 at = e + v * entry;
    hit.height = clamp(at.y, 0.0, 1.0);
    // The sun's light through the puff to the entry point, a little inside it.
    vec3 toSun = toForm(i, sun);
    float sunEntry;
    // Light scattered on through the cloud keeps its depths from going dark: a slower second falloff.
    float sunDepth = puffDepth(i, at + v * 0.02, toSun, sunEntry);
    hit.sunLight = 0.6 * exp(-0.6 * sunDepth) + 0.4 * exp(-0.08 * sunDepth);
    // The lobes' normals blended by nearness, so their creases read soft; the base faces down.
    vec3 sum = vec3(0.0, -0.4 * (1.0 - smoothstep(0.0, kPuffBaseRise, at.y)), 0.0);
    for (int j = 0; j < kCumulusLobes; j++) {
        vec4 lobe = lobes[j];
        if (lobe.w <= 0.0) {
            continue;
        }
        vec3 off = (at - lobe.xyz) / lobe.w;
        float w = max(1.3 - length(off), 0.0);
        sum += w * w * off;
    }
    hit.normal = normalize(fromForm(i, sum));
    return hit;
}

// The sky along unit ray d: the horizon-to-zenith gradient from the sea's horizon, and the sun's glow and disc.
vec3 skyAlong(vec3 d, vec3 horizon, vec3 zenith, vec3 sunColour, vec3 sun) {
    float elevation = asin(clamp(d.y, -1.0, 1.0)) + skyWord(kSkyHorizonDip);
    vec3 sky = mix(horizon, zenith, smoothstep(0.0, skyWord(kSkyZenithElevation), elevation));
    float facing = max(dot(d, sun), 0.0);
    sky = mix(sky, sunColour, clamp(pow(facing, 48.0) * 0.45 + pow(facing, 6.0) * 0.12, 0.0, 1.0));
    return mix(sky, vec3(255.0), smoothstep(0.99975, 0.9999, facing));
}

// Schlick's share of light a water surface of `normal` reflects along unit ray d.
float fresnelOf(vec3 normal, vec3 d) { return 0.02 + 0.98 * pow(1.0 - clamp(dot(normal, -d), 0.0, 1.0), 5.0); }

// Where unit ray d from eye (sky height eye.y over the sea under it) meets the sea: a sphere whose horizon lies the
// SkyShade's dip below level, or with no dip the plane. Its distance along d, or -1 where it passes over.
float seaRadius(float height) {
    float c = cos(skyWord(kSkyHorizonDip));
    return c < 1.0 ? height * c / (1.0 - c) : 0.0;
}
float seaHit(vec3 eye, vec3 d, float radius) {
    if (d.y >= 0.0) {
        return -1.0;
    }
    if (radius <= 0.0) {
        return eye.y / -d.y;
    }
    // From the sphere's centre radius below the sea under the eye; the root is taken in its cancellation-free form.
    float b = -(eye.y + radius) * d.y;
    float c = eye.y * (eye.y + 2.0 * radius);
    float disc = b * b - c;
    return disc < 0.0 ? -1.0 : c / (b + sqrt(disc));
}

// The sea where unit ray d from eye meets it at t: its colour by distance, the swell changing the sky's Fresnel
// reflection in it, and the sun's glint. dx and dy are the rays one target pixel across and down, so each wave fades
// to its mean where it would change by more than about half a turn a pixel, its slope's lost variance widening the
// glint instead.
vec3 seaAlong(vec3 eye, vec3 d, vec3 dx, vec3 dy, float t, float radius, vec3 horizon, vec3 zenith, vec3 sunColour,
              vec3 sun) {
    vec4 near = params.skySea[0];
    vec4 deep = params.skySea[1];
    vec4 light = params.skySea[2];
    vec3 hitPoint = eye + d * t;
    vec2 at = hitPoint.xz;
    float distance = length(at - eye.xz);
    vec3 colour = mix(near.rgb, deep.rgb, smoothstep(near.w, deep.w, distance));
    colour = mix(colour, horizon, pow(clamp(distance / light.x, 0.0, 1.0), 4.0));
    vec3 up = radius > 0.0 ? normalize(vec3(at.x - eye.x, hitPoint.y + radius, at.y - eye.z)) : vec3(0.0, 1.0, 0.0);
    float tx = seaHit(eye, dx, radius);
    float ty = seaHit(eye, dy, radius);
    vec2 stepX = tx > 0.0 ? (eye + dx * tx).xz - at : vec2(1e9);
    vec2 stepY = ty > 0.0 ? (eye + dy * ty).xz - at : vec2(1e9);
    vec2 slope = vec2(0.0);
    float lost = 0.0;
    for (int i = 0; i < kRecordSkyWaves; i++) {
        vec4 wave = params.skyWaves[i];
        float k = length(wave.xy);
        if (k <= 0.0) {
            continue;
        }
        float turn = max(abs(dot(wave.xy, stepX)), abs(dot(wave.xy, stepY)));
        float keep = 1.0 - smoothstep(0.5, 1.6, turn);
        slope += wave.xy / k * wave.z * keep * cos(dot(wave.xy, at) - wave.w);
        lost += 0.5 * wave.z * wave.z * (1.0 - keep * keep);
    }
    vec3 normal = normalize(up + vec3(-slope.x, 0.0, -slope.y));
    vec3 r = reflect(d, normal);
    r.y = abs(r.y);
    // The swell's reflection less the flat sea's, so the mean stays the colour by distance the title draws near the eye.
    vec3 mirror = reflect(d, up);
    mirror.y = abs(mirror.y);
    colour += 0.6 * (fresnelOf(normal, d) * skyAlong(r, horizon, zenith, sunColour, sun) -
                     fresnelOf(up, d) * skyAlong(mirror, horizon, zenith, sunColour, sun));
    // The glint's lobe widened by the reflection's lost angular variance (four times the slope's), its energy kept.
    float power = 1.0 / (1.0 / light.z + 4.0 * lost);
    return colour + sunColour * light.y * (power / light.z) * pow(max(dot(r, sun), 0.0), power);
}

// The puffs the ray through target pixel centre `p` may meet, a bit each (gpu::SkyPuffReach).
uvec2 puffsAt(vec2 p) {
    vec2 screen = p / float(S) - vec2(skyWord(kSkyCentreX), skyWord(kSkyCentreY));
    ivec2 bin = clamp(ivec2(floor(screen / float(kRecordSkyBinPixels))) + kRecordSkyBins / 2, 0, kRecordSkyBins - 1);
    return params.skyBins[bin.x].xy & params.skyBins[bin.y].zw;
}

// The unit view ray in sky space through target pixel centre `p` (VRAM-space target pixels).
vec3 skyRay(vec2 p) {
    vec2 screen = p / float(S) - vec2(skyWord(kSkyCentreX), skyWord(kSkyCentreY));
    vec3 v = vec3(screen / skyWord(kSkyFocal), 1.0);
    return normalize(vec3(dot(skyVector(kSkyView), v), dot(skyVector(kSkyView + 3u), v),
                          dot(skyVector(kSkyView + 6u), v)));
}

void main() {
    op = v_info.x;
    S = params.plane.x;
    ivec2 target = ivec2(gl_FragCoord.xy);
    vec2 p = vec2(target + params.plane.yz * S) + 0.5;
    vec3 d = skyRay(p);
    vec3 horizon = skyColour(kSkyHorizon);
    vec3 zenith = skyColour(kSkyZenith);
    vec3 sunColour = skyColour(kSkySunColour);
    vec3 sun = skyVector(kSkySun);
    vec3 sky = skyAlong(d, horizon, zenith, sunColour, sun);

    vec3 eye = skyVector(kSkyEye);
    vec3 colour = sky;
    float seaT = -1.0;
    if (eye.y > 0.0 && params.skySea[2].x > 0.0) {
        float radius = seaRadius(eye.y);
        seaT = seaHit(eye, d, radius);
        if (seaT > 0.0) {
            colour = seaAlong(eye, d, skyRay(p + vec2(1.0, 0.0)), skyRay(p + vec2(0.0, 1.0)), seaT, radius, horizon,
                              zenith, sunColour, sun);
        }
    }
    // The nearest two puffs a ray meets in front of the sea, the farther composited first.
    PuffHit nearest = PuffHit(-1.0, 0.0, 1.0, 1.0, vec3(0.0), 0.0);
    PuffHit behind = nearest;
    uvec2 puffs = puffsAt(p);
    while ((puffs.x | puffs.y) != 0u) {
        int i = puffs.x != 0u ? findLSB(puffs.x) : 32 + findLSB(puffs.y);
        if (i < 32) {
            puffs.x &= puffs.x - 1u;
        } else {
            puffs.y &= puffs.y - 1u;
        }
        PuffHit hit = puffHit(i, eye, d, sun);
        if (hit.alpha <= 0.0 || (seaT > 0.0 && hit.t > seaT)) {
            continue;
        }
        if (nearest.alpha <= 0.0 || hit.t < nearest.t) {
            behind = nearest;
            nearest = hit;
        } else if (behind.alpha <= 0.0 || hit.t < behind.t) {
            behind = hit;
        }
    }
    // Lit by the sun through the puff and by the sky round it: the crown white with the sky's tint, the base the
    // sky's own blue; toward the sun its thin edges glow.
    vec3 lit = mix(vec3(255.0), sunColour, 0.2);
    vec3 skyLight = mix(horizon, zenith, 0.3);
    vec3 crownAmbient = mix(vec3(255.0), skyLight, 0.4);
    vec3 baseAmbient = mix(skyLight, vec3(255.0), 0.2);
    float forward = pow(max(dot(d, sun), 0.0), 12.0);
    for (int layer = 0; layer < 2; layer++) {
        PuffHit hit = layer == 0 ? behind : nearest;
        if (hit.alpha <= 0.0) {
            continue;
        }
        float direct = hit.sunLight * (0.55 + 0.45 * max(dot(hit.normal, sun), 0.0));
        vec3 ambient = mix(baseAmbient, crownAmbient, smoothstep(0.0, 0.4, hit.height));
        vec3 c = ambient * (0.85 + 0.15 * direct) + lit * 0.25 * direct;
        c += lit * 0.6 * forward * (1.0 - hit.alpha);
        // Low puffs sink a little into the horizon's haze.
        c = mix(sky, c, 0.82 + 0.18 * smoothstep(0.0, 0.1, d.y + skyWord(kSkyHorizonDip)));
        // Far puffs softer, nearer the sky's colour.
        c = mix(c, sky, hit.haze);
        colour = mix(colour, c, hit.alpha);
    }
    colour += kBayer[(target.y & 3) * 4 + (target.x & 3)] * 0.5;
    uint maskSet = (v_op.x & kOpMaskSet) != 0u ? 0x8000u : 0u;
    write((pack(clamp(colour, vec3(0.0), vec3(255.0))) & 0x7FFFu) | maskSet);
}
#elif defined(RECORD_FLAME)
float flameWord(uint index) { return uintBitsToFloat(word(index)); }

// A lattice point's value for `seed`, 0..1, from integers alone so every GPU agrees.
float flameHash(ivec2 cell, uint seed) {
    uint h = (uint(cell.x) * 0x8DA6B343u) ^ (uint(cell.y) * 0xD8163841u) ^ (seed * 0xCB1AB31Fu);
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777216.0);
}

// Value noise: the lattice's values blended smoothly between its points.
float flameNoise(vec2 q, uint seed) {
    vec2 whole = floor(q);
    vec2 f = q - whole;
    vec2 w = f * f * (3.0 - 2.0 * f);
    ivec2 c = ivec2(whole);
    float a = flameHash(c, seed);
    float b = flameHash(c + ivec2(1, 0), seed);
    float d = flameHash(c + ivec2(0, 1), seed);
    float e = flameHash(c + ivec2(1, 1), seed);
    return mix(mix(a, b, w.x), mix(d, e, w.x), w.y);
}

// `octaves` octaves, each twice as fine and half as strong, 0..1.
float flameFbm(vec2 q, uint seed, uint octaves) {
    float sum = 0.0;
    float strength = 0.5;
    float total = 0.0;
    for (uint octave = 0u; octave < octaves; octave++) {
        sum += strength * flameNoise(q, seed + octave * 0x9E3779B9u);
        total += strength;
        q = q * 2.03 + vec2(1.7, 9.2);
        strength *= 0.5;
    }
    return sum / total;
}

// The flame's heat (0 none, 1 its core) at flame-space x (half widths across) and y (heights up) at `time` ticks, at
// strength `life`.
float flameHeat(float x, float y, float time, float life, uint seed) {
    float rise = clamp(y, 0.0, 1.3);
    // A coarse sway bends the whole flame, more the higher it reaches.
    float sway = flameFbm(vec2(x * 1.4 + 3.1, y * 1.3 - time * 0.03), seed ^ 0x51u, 3u);
    float xw = x + (sway - 0.5) * 1.4 * rise;
    // Licks: noise stretched up the flame, rising faster than the sway.
    float licks = flameFbm(vec2(xw * 4.0 + sway * 1.5, y * 1.9 - time * 0.10), seed, 4u);
    // A rounded foot, tapering to a point.
    float width = pow(max(1.0 - y * 0.85, 0.02), 0.9);
    float body = y < 0.0 ? 1.0 - length(vec2(xw, y / 0.3)) : 1.0 - abs(xw) / width;
    // The licks eat the body, harder as it rises: tongues and torn-off wisps. Faint at its foot, as fire is, so what
    // burns shows through it.
    float heat = clamp(body * 1.3 - (licks - 0.3) * (0.6 + 2.2 * rise) - 0.35 * rise, 0.0, 1.0);
    return heat * smoothstep(-0.3, 0.15, y) * clamp(life, 0.0, 1.0);
}

// A plume's heat, as flameHeat's: an egg-shaped body hottest at its foot and cooling evenly to its tip, as hot across
// most of its width, its cooler top torn into tongues. What shows through its top keeps its own shading.
float plumeHeat(float x, float y, float time, float life, uint seed) {
    float rise = clamp(y, 0.0, 1.3);
    float sway = flameFbm(vec2(x * 1.4 + 3.1, y * 1.3 - time * 0.03), seed ^ 0x51u, 3u);
    float xw = x + (sway - 0.5) * 0.7 * rise;
    float licks = flameFbm(vec2(xw * 4.0 + sway * 1.5, y * 1.9 - time * 0.10), seed, 4u);
    float up = y - 0.3;
    float below = up / 0.58;
    float width = 0.95 * (up < 0.0 ? sqrt(max(1.0 - below * below, 0.0)) : 1.0 - pow(min(up, 1.0), 1.7));
    float side = min(abs(xw) / max(width, 0.02), 2.0);
    float core = max(1.08 - 1.2 * rise, 0.0) * (1.0 - side * side * side);
    float heat = core - (licks - 0.45) * (0.7 + 1.3 * rise) - 0.6 * smoothstep(0.6, 1.2, y) - clamp(side - 1.0, 0.0, 1.0);
    return clamp(heat, 0.0, 1.0) * smoothstep(-0.3, 0.05, y) * clamp(life, 0.0, 1.0);
}

// A burst's heat: a ball swelling about the middle of its bound as it ages (`life` 0..1), its noise rising, burning
// out by its end (present::FlameShade::kBurstCentre and the bound's half extents).
float burstHeat(float x, float y, float time, float life, uint seed) {
    float age = clamp(life, 0.0, 1.0);
    vec2 q = vec2(x / 1.3, (y - 0.575) / 0.875);
    float radius = 0.45 + 0.55 * sqrt(age);
    float n = flameFbm(vec2(q.x * 2.2, q.y * 2.2 - time * 0.12), seed, 3u);
    float body = 1.0 - length(q) / radius;
    return clamp((body * 1.4 - (n - 0.4) * (0.6 + age)) * pow(1.0 - age, 1.5), 0.0, 1.0);
}

void main() {
    op = v_info.x;
    S = params.plane.x;
    ivec2 target = ivec2(gl_FragCoord.xy);
    vec2 at = (vec2(target + params.plane.yz * S) + 0.5) / float(S);
    vec2 base = vec2(flameWord(kFlameBase), flameWord(kFlameBase + 1u));
    vec2 up = vec2(flameWord(kFlameUp), flameWord(kFlameUp + 1u));
    float height = max(length(up), 1.0e-3);
    float width = max(flameWord(kFlameHalfWidth), 1.0e-3);
    vec2 along = up / height;
    vec2 across = vec2(-along.y, along.x);
    vec2 d = at - base;
    float x = dot(d, across) / width;
    float y = dot(d, along) / height;
    // Outside its bound (present::FlameShade::corners).
    if (y < -0.3 || y > 1.45 || abs(x) > 1.3) {
        discard;
    }
    float time = flameWord(kFlameTime);
    uint seed = word(kFlameSeed);
    float life = flameWord(kFlameLife);
    uint form = word(kFlameForm);
    vec3 dark = flatColour(word(kFlameRamp));
    vec3 middle = flatColour(word(kFlameRamp + 1u));
    vec3 bright = flatColour(word(kFlameRamp + 2u));
    uint shape = form & 0xFFu; // present::FlameShade::Shape
    float heat = shape == 1u   ? burstHeat(x, y, time, life, seed)
                 : shape == 2u ? plumeHeat(x, y, time, life, seed)
                               : flameHeat(x, y, time, life, seed);
    vec3 colour = heat < 0.5 ? mix(dark, middle, heat * 2.0) : mix(middle, bright, heat * 2.0 - 1.0);
    // A crisp edge, dimmer where it is cool.
    vec3 glow = colour * smoothstep(0.0, 0.12, heat) * (0.35 + 0.65 * smoothstep(0.0, 0.6, heat));
    // Sparks rise from the body, each lane's path and life its own, fading in and out so none pops.
    uint sparks = min(form >> 8, 8u);
    for (uint k = 0u; k < sparks; k++) {
        float period = 36.0 + 36.0 * flameHash(ivec2(int(k), 17), seed);
        float cycles = time / period + flameHash(ivec2(int(k), 29), seed);
        float phase = fract(cycles);
        float lane = (flameHash(ivec2(int(k), int(floor(cycles))), seed ^ 0xA5u) - 0.5) * 1.2;
        float sway = 0.15 * sin(phase * 9.0 + 6.28 * flameHash(ivec2(int(k), 41), seed));
        vec2 spark = base + up * (0.8 + phase * 0.6) + across * width * (lane * (1.0 - 0.3 * phase) + sway);
        float reach = max(0.5, width * 0.04) * (1.0 - 0.5 * phase);
        vec2 off = at - spark;
        glow += bright * 1.8 * exp(-dot(off, off) / (reach * reach)) * (1.0 - phase) * smoothstep(0.0, 0.1, phase);
    }
    uvec3 added = uvec3(min(floor(glow * 0.125 + (kBayer[(target.y & 3) * 4 + (target.x & 3)] + 0.5) / 16.0), vec3(31.0)));
    if (all(equal(added, uvec3(0u)))) {
        discard;
    }
#ifdef RECORD_FETCH
    uint dst = halfword(subpassLoad(u_targetNow).rg);
#else
    uint dst = halfword(texelFetch(u_target, target, 0).rg);
#endif
    uint flags = v_op.x;
    if ((flags & kOpMaskCheck) != 0u && (dst & 0x8000u) != 0u) {
        discard;
    }
    uvec3 sum = min(((uvec3(dst) >> uvec3(0u, 5u, 10u)) & 0x1Fu) + added, uvec3(31u));
    write(packChannels(sum) | ((flags & kOpMaskSet) != 0u ? 0x8000u : 0u));
}
#elif defined(RECORD_LAVA)
float lavaWord(uint index) { return uintBitsToFloat(word(index)); }

// A plane of the op (RecordLavaField) at `at`.
float lavaPlane(uint index, vec2 at) {
    return lavaWord(index) + dot(vec2(lavaWord(index + 1u), lavaWord(index + 2u)), at);
}

// A lattice point's value for `seed`, -0.5..0.5, from integers alone so every GPU agrees; the lattice wraps at 65536.
float lavaHash(ivec3 cell, uint seed) {
    uvec3 c = uvec3(cell) & 0xFFFFu;
    uint h = (c.x * 0x8DA6B343u) ^ (c.y * 0xD8163841u) ^ (c.z * 0x9E3779B1u) ^ (seed * 0xCB1AB31Fu);
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    h *= 0x846CA68Bu;
    h ^= h >> 16;
    return float(h >> 8) * (1.0 / 16777216.0) - 0.5;
}

// How strong each size of shape is: fitted, with the rest of the pattern's numbers, to Tomba! 2's eight lava pictures.
const float kLavaStrength[8] = float[](1.0, 0.72, 0.4, 0.2, 0.1, 0.05, 0.025, 0.0125);

float lavaLayer(ivec3 cell, vec2 w, uint seed) {
    return mix(mix(lavaHash(cell, seed), lavaHash(cell + ivec3(1, 0, 0), seed), w.x),
               mix(lavaHash(cell + ivec3(0, 1, 0), seed), lavaHash(cell + ivec3(1, 1, 0), seed), w.x), w.y);
}

// Smooth noise at `place` (pattern tiles) with `size` lattice points a tile, turned by `turn`, that becomes another in
// 1 / `pace` ticks while it scrolls a tile along z in 64. How far the ticks took it is counted in 65536ths of a lattice
// step, so it moves as evenly after hours as at the start.
float lavaNoise(vec2 place, float size, float turn, float pace, uint seed, uint tick, float share) {
    float c = cos(turn);
    float s = sin(turn);
    vec3 pitch = round(vec3(vec2(-s, c) * size / 64.0, pace) * 65536.0);
    ivec3 gone = ivec3(pitch) * int(tick);
    vec3 q = vec3(vec2(place.x * c - place.y * s, place.x * s + place.y * c) * size, 0.0) +
             (vec3(gone & 0xFFFF) + pitch * share) / 65536.0;
    vec3 whole = floor(q);
    vec3 f = q - whole;
    ivec3 cell = ivec3(whole) + (gone >> 16);
    vec2 w = f.xy * f.xy * f.xy * (f.xy * (f.xy * 6.0 - 15.0) + 10.0);
    return mix(lavaLayer(cell, w, seed), lavaLayer(cell + ivec3(0, 0, 1), w, seed), f.z * f.z * (3.0 - 2.0 * f.z));
}

void main() {
    op = v_info.x;
    S = params.plane.x;
    ivec2 target = ivec2(gl_FragCoord.xy);
    uint flags = v_op.x;
    if ((flags & kOpMaskCheck) != 0u) {
#ifdef RECORD_FETCH
        uint dst = halfword(subpassLoad(u_targetNow).rg);
#else
        uint dst = halfword(texelFetch(u_target, target, 0).rg);
#endif
        if ((dst & 0x8000u) != 0u) {
            discard;
        }
    }
    vec2 at = (vec2(target + params.plane.yz * S) + 0.5) / float(S);
    vec2 across = vec2(1.0 / float(S), 0.0);
    float depth = 1.0 / max(lavaPlane(kLavaNearness, at), 1.0e-9);
    vec2 place = vec2(lavaPlane(kLavaX, at), lavaPlane(kLavaZ, at)) * depth;
    // How far the next pixels lie on the pattern: what is finer than a pixel is left out before it can shimmer.
    vec2 nextX = vec2(lavaPlane(kLavaX, at + across), lavaPlane(kLavaZ, at + across)) /
                 max(lavaPlane(kLavaNearness, at + across), 1.0e-9) - place;
    vec2 nextY = vec2(lavaPlane(kLavaX, at + across.yx), lavaPlane(kLavaZ, at + across.yx)) /
                 max(lavaPlane(kLavaNearness, at + across.yx), 1.0e-9) - place;
    float span = 0.7 * max(length(nextX), length(nextY));
    uint tick = word(kLavaTick);
    float share = lavaWord(kLavaShare);
    // Larger shapes pull the smaller ones along.
    place += 0.05 * vec2(lavaNoise(place, 4.3, 0.9, 0.1, 21u, tick, share),
                         lavaNoise(place, 4.3, 2.1, 0.1, 22u, tick, share));
    // Eight sizes of shapes, each about half the one before; the finer change the faster.
    float sum = 0.0;
    float size = 3.9;
    float pace = 0.115;
    for (uint octave = 0u; octave < 8u; octave++) {
        float kept = kLavaStrength[octave] * (1.0 - smoothstep(0.5, 1.0, span * size));
        if (kept <= 0.0) {
            break;
        }
        sum += kept * lavaNoise(place, size, 0.6 * float(octave) + 0.3, pace, octave + 1u, tick, share);
        size *= 2.03;
        pace *= 1.35;
    }
    // As much of each brightness as Tomba! 2's eight pictures hold (0 dark, 15.5 bright).
    sum = clamp(sum, -0.74, 0.74);
    float level = clamp(7.67 + sum * (16.2 + sum * (1.75 - 8.36 * sum)), 0.0, 15.5) / 7.75;
    vec3 dark = flatColour(word(kLavaRamp));
    vec3 middle = flatColour(word(kLavaRamp + 1u));
    vec3 bright = flatColour(word(kLavaRamp + 2u));
    vec3 colour = level < 1.0 ? mix(dark, middle, level) : mix(middle, bright, level - 1.0);
    colour *= clamp(lavaPlane(kLavaLight, at) * depth, 0.0, 1.0);
    colour += kBayer[(target.y & 3) * 4 + (target.x & 3)] * 0.5;
    write((pack(min(colour, vec3(255.0))) & 0x7FFFu) | ((flags & kOpMaskSet) != 0u ? 0x8000u : 0u));
}
#elif defined(RECORD_OPAQUE)
// An op that can never discard (RecordRasterizer, needsDiscard): a fill, or an untextured triangle, sprite or line
// pixel with no mask test and no skipped rows. A shader with no discard keeps Apple GPUs' hidden-surface removal, so
// the pixels a later opaque draw covers are never shaded. Each path is main's below for the same op.
void main() {
    uint flags = v_op.x;
    uint kind = flags & kOpKindMask;
    if (kind == kRecordOpKindFill) {
        write(v_op.y);
        return;
    }
    uint fore;
    if (kind == kRecordOpKindLinePixel) {
        fore = pack(flatColour(v_info.y));
    } else if (kind == kRecordOpKindTriangle) {
        fore = pack(gouraud());
    } else {
        fore = pack(flatColour(v_op.y));
    }
    if ((flags & kOpShadow) != 0u) {
        fore = shadowed(fore, ivec2(gl_FragCoord.xy) + params.plane.yz * params.plane.x, flags);
    }
    if ((flags & kOpSemi) != 0u) {
#ifdef RECORD_FETCH
        uint dst = halfword(subpassLoad(u_targetNow).rg);
#else
        uint dst = halfword(texelFetch(u_target, ivec2(gl_FragCoord.xy), 0).rg);
#endif
        fore = blend(fore, dst, (flags >> kOpBlendShift) & 3u);
    }
    write((fore & 0x7FFFu) | ((flags & kOpMaskSet) != 0u ? 0x8000u : 0u));
}
#else
void main() {
    op = v_info.x;
    bool ui = v_info.z == kMappingCropUi;
    S = ui ? params.ui.x : params.plane.x;
    Sv = params.plane.w;
    ivec2 target = ivec2(gl_FragCoord.xy);
    ivec2 p = target + (ui ? params.ui.yz : params.plane.yz * S);
    uint flags = v_op.x;
    uint kind = flags & kOpKindMask;
#ifdef RECORD_DEPTH_MARK
    // The polygon's 1/z here, left moved back by its bin, within SZ's 16-bit range as the test clamps it.
    gl_FragDepth = 1.0 / clamp(1.0 / max(gl_FragCoord.z, 1.0e-6) + depthBack(), 1.0, 65536.0);
    // The group's test draw marked in stencil exactly the pixels it drew, and a group's polygons cover no pixel twice,
    // so a marked pixel this shape covers is its own: the texel, blend and mask work that decided it is not repeated.
    return;
#endif
    bool maskCheck = (flags & kOpMaskCheck) != 0u;
    // Only a blend, a mask test or a recolour reads the target (RecordRasterizer runs every other op through pipelines
    // that never fetch it, so on Metal they keep the GPU's free ordering and hidden-surface removal).
    uint dst = 0u;
    if ((flags & (kOpSemi | kOpMaskCheck)) != 0u || kind == kRecordOpKindRecolour) {
#ifdef RECORD_FETCH
        dst = halfword(subpassLoad(u_targetNow).rg);
#else
        dst = halfword(texelFetch(u_target, target, 0).rg);
#endif
    }
    uint maskSet = (flags & kOpMaskSet) != 0u ? 0x8000u : 0u;
    int vramWidth = kVramWidth * S;
    int vramHeight = kVramHeight * S;
#if !defined(RECORD_TRIANGLE) && !defined(RECORD_SPRITE)
    if (kind == kRecordOpKindFill) {
        write(v_op.y);
        return;
    }
#endif
#ifndef RECORD_LEAN
    if (kind == kRecordOpKindCopy) {
        int rx = wrap(p.x - int(word(kOpOriginX)) * S, vramWidth);
        int ry = wrap(p.y - int(word(kOpOriginY)) * S, vramHeight);
        // A placed copy reads its source shifted by the target pixels its place moved against its destination; a crop
        // canvas takes its whole pixels, at the image's scale.
        ivec2 shift = v_info.z == kMappingPlane ? ivec2(int(word(kOpShiftX)), int(word(kOpShiftY))) : ivec2(0);
        ivec2 src = ivec2(wrap(int(word(kOpSourceX)) * Sv + rx * Sv / S + shift.x, kVramWidth * Sv),
                          wrap(int(word(kOpSourceY)) * Sv + ry * Sv / S + shift.y, kVramHeight * Sv));
        if (maskCheck && (dst & 0x8000u) != 0u) {
            discard;
        }
        write(fetch(src) | maskSet);
        return;
    }
    if (kind == kRecordOpKindUpload) {
        ivec2 n = native(p);
        int rx = wrap(n.x - int(word(kOpOriginX)), kVramWidth);
        int ry = wrap(n.y - int(word(kOpOriginY)), kVramHeight);
        if (maskCheck && (dst & 0x8000u) != 0u) {
            discard;
        }
        write(poolPixel(word(kOpPool) + uint(ry) * word(kOpSourceX) + uint(rx)) | maskSet);
        return;
    }
    if (kind == kRecordOpKindRecolour) {
        write(recoloured(dst));
        return;
    }
#endif
#if !defined(RECORD_SPRITE)
    if ((flags & kOpFade) != 0u &&
        (float(word(kOpShown)) + 0.5) / 256.0 <= (kBayer[(target.y & 3) * 4 + (target.x & 3)] + 0.5) / 16.0) {
        discard;
    }
#endif
    bool textured = (flags & kOpTextured) != 0u;
    uint fore;
#if !defined(RECORD_TRIANGLE) && !defined(RECORD_SPRITE)
    if (kind == kRecordOpKindLinePixel) {
        fore = pack(flatColour(v_info.y));
    } else
#endif
    {
        vec3 rgb;
        uint u = 0u;
        uint v = 0u;
        uint fu = 0u;
        uint fv = 0u;
#if defined(RECORD_TRIANGLE)
        {
#elif defined(RECORD_SPRITE)
        if (false) {
#else
        if (kind == kRecordOpKindTriangle) {
#endif
            // The console takes the whole part of each 8.24 interpolant, u and v mod 256, and the fraction's top byte
            // picks the target pixel inside a texel's scaled block.
            rgb = gouraud();
            uvec4 limits = (uvec4(v_texels) >> uvec4(0u, 8u, 16u, 24u)) & 0xFFu;
            vec2 uv = clamp(v_uv / v_w, vec2(limits.xz), vec2(limits.yw) + 255.0 / 256.0);
            vec2 whole = floor(uv);
            u = uint(int(whole.x)) & 0xFFu;
            v = uint(int(whole.y)) & 0xFFu;
            fu = min(uint((uv.x - whole.x) * 256.0), 255u);
            fv = min(uint((uv.y - whole.y) * 256.0), 255u);
        }
#if !defined(RECORD_TRIANGLE)
        else {
            rgb = flatColour(v_op.y);
            int du = (flags & kOpFlipX) != 0u ? -1 : 1;
            int dv = (flags & kOpFlipY) != 0u ? -1 : 1;
            // The native pixel of the sprite this fragment shows, the sprite moved by its place.
            ivec2 shift = v_sprite.zw;
            ivec2 m = (p - shift + kVramWidth * S) / S - kVramWidth;
            u = uint(v_sprite.x + m.x * du) & 0xFFu;
            v = uint(v_sprite.y + m.y * dv) & 0xFFu;
            // A sprite's texel spans its native pixel: the target pixel inside it, mirrored when flipped.
            ivec2 inside = p - shift - m * S;
            inside = ivec2(du < 0 ? S - 1 - inside.x : inside.x, dv < 0 ? S - 1 - inside.y : inside.y);
            fu = uint((inside.x * 256 + 128) / S);
            fv = uint((inside.y * 256 + 128) / S);
        }
#endif
#ifndef RECORD_LEAN
        if ((flags & kOpSurface) != 0u) {
            if (maskCheck && (dst & 0x8000u) != 0u) {
                discard;
            }
            uint shaded = surface(p, u, v, fu, fv, flags, rgb, dst);
            if (shaded == 0xFFFFFFFFu) {
                discard;
            }
            write(shaded | maskSet);
            return;
        }
#endif
        if (textured) {
#ifdef RECORD_LEAN
            fore = texel(u, v, fu, fv, flags);
#else
            if ((flags & kOpReadBack) != 0u) {
                fore = readBackTexel(p, flags);
            } else if ((flags & kOpReplace) != 0u) {
                bool covered;
                fore = replaceTexel(u, v, fu, fv, flags, covered);
                if (!covered) {
                    discard;
                }
            } else if ((flags & kOpOutline) != 0u && params.outline.x > 0) {
                fore = outlineTexel(u, v, fu, fv, flags);
            } else {
                fore = texel(u, v, fu, fv, flags);
            }
#endif
#ifndef RECORD_LEAN
            if (fore == 0u && (flags & kOpReplace) == 0u) {
#else
            if (fore == 0u) {
#endif
                discard;
            }
            if ((flags & kOpModulate) != 0u) {
                fore = modulate(fore, rgb);
            }
        } else {
            fore = pack(rgb);
        }
    }
    if ((flags & kOpShadow) != 0u) {
        fore = shadowed(fore, p, flags);
    }
    if ((flags & kOpSemi) != 0u && (fore & 0x8000u) != 0u) {
        fore = blend(fore, dst, (flags >> kOpBlendShift) & 3u);
    }
    if (maskCheck && (dst & 0x8000u) != 0u) {
        discard;
    }
    write(textured ? (fore | maskSet) : ((fore & 0x7FFFu) | maskSet));
}
#endif
