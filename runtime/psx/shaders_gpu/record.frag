#version 450
#extension GL_GOOGLE_include_directive : require
// Record rasterizer: one target pixel per fragment, by the console's rules; record_raster_setup.h sets up each op. A
// triangle's coverage and interpolants are the hardware's; a rect's pixels are worked out here.
// The target is a plane: the VRAM image or a display canvas, whose pixel p is VRAM-space pixel p + origin * scale.
// A crop canvas's UI quads (kMappingCropUi) map instead at the UI scale from the UI origin.
#include "record_op.glsl"
// RECORD_OPAQUE: only ops that never discard (see its main).
// RECORD_LEAN: only triangles, sprites, line pixels and fills, texturing from VRAM alone (no read-back or outline
// text); the smaller shader keeps more pixels in flight, and RecordRasterizer runs every other op through the full one.
// RECORD_TRIANGLE, RECORD_SPRITE (with RECORD_LEAN): a lean shader for that kind of op alone.
// RECORD_SKY: Sky ops alone (present::SkyShade): a gradient and the sun along each pixel's view ray, under the record's
// cloud puffs, and below the horizon its sea (present::SkyScene), dithered to 15 bits.
// RECORD_DEPTH_MARK: a depth group's or Model's mark, only the polygon's coverage and its moved-back depth (see main).
// Every other depth-tested draw tests and writes the 1/z record.vert interpolates, so it keeps early depth testing.

layout(location = 0) flat in uvec4 v_info;
layout(location = 1) noperspective in vec3 v_colour; // a triangle's colour interpolants, channel units
layout(location = 2) noperspective in vec2 v_uv;     // its texel interpolants
layout(location = 3) flat in uint v_texels;          // the texels it samples (RecordShape::texels)
layout(location = 4) flat in uvec4 v_op;     // its op's kOpFlags, kOpColour and kOpClut (record.vert)
layout(location = 5) flat in uvec4 v_window; // its op's texture window: kOpWindowXAnd, XAdd, YAnd, YAdd
layout(location = 6) flat in ivec4 v_sprite; // a sprite's texel base and place (record.vert)
layout(location = 7) noperspective in float v_w; // 1/z of a perspective-correct triangle, else 1
layout(location = 8) noperspective in float v_trueDepth; // a depth-tested triangle's 1/z without its sort bias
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
// fontPlaces: each outline font's first texel across VRAM and its atlas row; fontSizes: its width and height, then its
// lettering's first fill index and their count. A kOpShadow op's pixel: shadowView (focal, centre in VRAM, strength)
// gives its view position from its 1/z; shadowRows[i].xyz . view + shadowRows[i].w its view position from the light,
// whose x and y shadowMap (origin, texels a world unit) puts on the map.
layout(set = 3, binding = 0) uniform Params {
    ivec4 plane; ivec4 ui; ivec4 outline; ivec4 faces; ivec4 fontPlaces[kRecordOutlineFonts];
    ivec4 fontSizes[kRecordOutlineFonts];
    vec4 shadowView; vec4 shadowRows[3]; vec4 shadowMap;
    // A kOpSurface op's pixel (present::SurfaceScene): surfaceRows[i].xyz . ray is its view ray's world direction and
    // surfaceRows[i].w the eye; surfaceView focal, centre in VRAM, full shade; surfaceWaves amplitude, kx, kz, shift;
    // surfaceLight heading x and z, slope light, caustic fade pixels; surfaceOrigin the caustic's x and z and its tile;
    // surfaceRippleShape k, speed, decay and trail; surfaceRipples each one's x, z, age and amplitude.
    vec4 surfaceRows[3]; vec4 surfaceView; vec4 surfaceWaves[3]; vec4 surfaceLight; vec4 surfaceOrigin;
    vec4 surfaceRippleShape; vec4 surfaceRipples[kRecordSurfaceRipples];
    // Sky ops' clouds (present::SkyScene): each puff's underside centre in sky space and its half-width (0 for none),
    // then its long axis's x and z, its seed and its height over its half-width; skySea the sea's near and deep colours
    // with where the deep one starts and is whole, then where it is all horizon (0: no sea), the glint's strength and
    // sharpness; skyWaves each wave's numbers along x and z, slope and phase.
    vec4 skyPuffs[kRecordSkyPuffs]; vec4 skyShapes[kRecordSkyPuffs]; vec4 skySea[3]; vec4 skyWaves[kRecordSkyWaves];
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

ivec2 unpackHalves(uint word) { return ivec2(int(word << 16) >> 16, int(word) >> 16); }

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

float median(vec3 d) { return max(min(d.r, d.g), min(max(d.r, d.g), d.b)); }

// outline_text.h kLetteringSlot.
const uint kLetteringSlot = 255u;

// A word glyph's fill `shade` of the way down its letter: the font's run of fill indices (OutlineLettering), blended.
uint letteringFill(float shade, uint font) {
    int first = params.fontSizes[font].z;
    int count = params.fontSizes[font].w;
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
            return letteringFill(distance.b, font);
        }
        return distance.g >= 0.5 ? clutEntry(v_op.z + uint(indices.g * 255.0 + 0.5)) : 0u;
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
    } else {
        return 0u;
    }
    return clutEntry(v_op.z + index);
}

// Colour as whole channel values 0..255 in floats. Each step below is exact: the products stay under 2^24 and every
// scale is a power of two, so these are the console's integer shifts and clamps bit for bit.
uint packChannels(uvec3 c) { return c.r | (c.g << 5) | (c.b << 10); }

uint pack(vec3 rgb) { return 0x8000u | packChannels(uvec3(rgb * 0.125)); }

// The gouraud colour at this pixel: the whole part of each interpolant, clamped.
vec3 gouraud() { return clamp(floor(v_colour), vec3(0.0), vec3(255.0)); }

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
// How much nearer the light than a receiver its shadow map's caster must stand to shade it, as a share of its depth: a
// receiver's own surface is no caster of itself.
const float kShadowBias = 1.012;

// `fore` at VRAM-space target pixel `p` of a kOpShadow triangle, darkened by the part of a 3x3 texel patch around it
// on the shadow map whose casters stand nearer the light; dithered to 15 bits.
uint shadowed(uint fore, ivec2 p) {
    float inverse = v_trueDepth;
    if (inverse <= 0.0) {
        return fore;
    }
    float z = 1.0 / inverse;
    vec2 screen = (vec2(p) + 0.5) / float(params.plane.x) - params.shadowView.yz;
    vec3 view = vec3(screen / params.shadowView.x * z, z);
    vec3 light = vec3(dot(params.shadowRows[0].xyz, view) + params.shadowRows[0].w,
                      dot(params.shadowRows[1].xyz, view) + params.shadowRows[1].w,
                      dot(params.shadowRows[2].xyz, view) + params.shadowRows[2].w);
    if (light.z <= 1.0) {
        return fore;
    }
    vec2 place = (light.xy - params.shadowMap.xy) * params.shadowMap.z;
    ivec2 size = textureSize(u_shadow, 0);
    ivec2 centre = ivec2(floor(place));
    float receiver = light.z / kShadowBias;
    float covered = 0.0;
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            ivec2 at = centre + ivec2(x, y);
            if (all(greaterThanEqual(at, ivec2(0))) && all(lessThan(at, size)) &&
                texelFetch(u_shadow, at, 0).r < receiver) {
                covered += 1.0;
            }
        }
    }
    if (covered == 0.0) {
        return fore;
    }
    float keep = 1.0 - params.shadowView.w * covered / 9.0;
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

// A puff's spheres in its own frame (x along its long axis, y up from its flat underside, z across) in units of its
// half-width: centre and radius. Its seed shifts and scales each a little, so no two puffs are alike.
const int kPuffSpheres = 6;
const vec4 kPuffSphere[kPuffSpheres] = vec4[](vec4(0.0, 0.3, 0.0, 0.48), vec4(-0.43, 0.18, 0.08, 0.37),
                                               vec4(0.46, 0.16, -0.07, 0.35), vec4(-0.75, 0.08, 0.0, 0.25),
                                               vec4(0.77, 0.06, 0.04, 0.23), vec4(0.17, 0.58, 0.1, 0.3));
// Their height over the half-width, which a puff's own height scales; a sphere around them all.
const float kPuffHeight = 0.92;
const vec4 kPuffBound = vec4(0.0, 0.3, 0.0, 1.2);

float seedHash(float seed, float salt) { return fract(sin(seed * 12.9898 + salt * 78.233) * 43758.5453); }

// The nearest surface a view ray meets on a puff, or the rim nearest it: its distance, coverage (0 to 1, the
// silhouette's edge over one pixel) and normal. Coverage 0 when it passes clear.
struct PuffHit { float t; float cover; vec3 normal; };

PuffHit puffHit(vec3 eye, vec3 d, vec4 puff, vec4 shape, float pixel) {
    PuffHit hit = PuffHit(-1.0, 0.0, vec3(0.0));
    float size = puff.w;
    // Worked in the puff's space with its height scaled to the spheres': a ray point eye + t d stays at t.
    vec3 squash = vec3(1.0, kPuffHeight / max(shape.w, 0.05), 1.0);
    vec3 e = puff.xyz + (eye - puff.xyz) * squash;
    vec3 dq = d * squash;
    float a = dot(dq, dq);
    vec3 axis = vec3(shape.x, 0.0, shape.y);
    vec3 across = vec3(-shape.y, 0.0, shape.x);
    vec3 up = vec3(0.0, 1.0, 0.0);
    vec3 bound = puff.xyz + kPuffBound.y * size * up - e;
    float tb = dot(bound, dq) / a;
    if (tb <= 0.0 || dot(bound, bound) - tb * tb * a > kPuffBound.w * kPuffBound.w * size * size) {
        return hit;
    }
    float floorY = puff.y;
    float footprint = tb * pixel;
    vec4 spheres[kPuffSpheres];
    for (int i = 0; i < kPuffSpheres; i++) {
        vec4 s = kPuffSphere[i];
        float h = seedHash(shape.z, float(i));
        float g = seedHash(shape.z, float(i) + 17.0);
        vec3 local = vec3(s.x + (h - 0.5) * 0.2, s.y + (g - 0.5) * 0.12, s.z);
        spheres[i] = vec4(puff.xyz + (axis * local.x + up * local.y + across * local.z) * size,
                          s.w * (0.86 + 0.28 * g) * size);
    }
    float best = 1e30;
    float rimT = -1.0;
    vec3 rimNormal = vec3(0.0);
    for (int i = 0; i < kPuffSpheres; i++) {
        vec3 oc = e - spheres[i].xyz;
        float r = spheres[i].w;
        float closest = -dot(oc, dq) / a;
        vec3 apartVector = oc + dq * closest;
        float apart = length(apartVector);
        // The silhouette's coverage, where the ray's closest point to the centre stands above the underside.
        float closestY = e.y + dq.y * closest;
        float cover = clamp((r - apart) / footprint + 0.5, 0.0, 1.0) *
                      clamp((closestY - floorY) / footprint + 0.5 + step(apart, r), 0.0, 1.0);
        if (cover > hit.cover) {
            hit.cover = cover;
            // A pixel past every surface takes the rim where this silhouette is nearest.
            rimT = closest;
            rimNormal = normalize(apartVector * squash);
        }
        float disc = r * r - apart * apart;
        if (disc <= 0.0) {
            continue;
        }
        float chord = sqrt(disc / a);
        float t0 = closest - chord;
        float t1 = closest + chord;
        if (t1 <= 0.0) {
            continue;
        }
        float t = t0;
        vec3 normal = vec3(0.0, -1.0, 0.0);
        if (e.y + dq.y * t0 < floorY) {
            // Below the underside: the ray meets it inside this sphere, or passes under.
            if (dq.y <= 0.0) {
                continue;
            }
            t = (floorY - e.y) / dq.y;
            if (t > t1) {
                continue;
            }
        } else {
            normal = vec3(1.0); // smoothed below
        }
        if (t < best) {
            best = t;
            hit.t = t;
            hit.normal = normal;
        }
    }
    if (hit.t < 0.0) {
        hit.t = rimT;
        hit.normal = rimNormal;
        return hit;
    }
    if (hit.normal.x > 0.5) {
        // The spheres' normals blended by nearness, so their creases read soft.
        vec3 p = e + dq * hit.t;
        vec3 sum = vec3(0.0);
        for (int i = 0; i < kPuffSpheres; i++) {
            vec3 off = (p - spheres[i].xyz) / spheres[i].w;
            float w = max(1.3 - length(off), 0.0);
            sum += w * w * off;
        }
        hit.normal = normalize(sum * squash);
    }
    return hit;
}

// The sky along unit ray d: the horizon-to-zenith gradient and the sun's glow and disc.
vec3 skyAlong(vec3 d, vec3 horizon, vec3 zenith, vec3 sunColour, vec3 sun) {
    float elevation = asin(clamp(d.y, -1.0, 1.0));
    vec3 sky = mix(horizon, zenith, smoothstep(0.0, skyWord(kSkyZenithElevation), elevation));
    float facing = max(dot(d, sun), 0.0);
    sky = mix(sky, sunColour, clamp(pow(facing, 48.0) * 0.45 + pow(facing, 6.0) * 0.12, 0.0, 1.0));
    return mix(sky, vec3(255.0), smoothstep(0.99975, 0.9999, facing));
}

// Schlick's share of light a water surface of `normal` reflects along unit ray d.
float fresnelOf(vec3 normal, vec3 d) { return 0.02 + 0.98 * pow(1.0 - clamp(dot(normal, -d), 0.0, 1.0), 5.0); }

// The sea where unit ray d from eye meets it below the horizon: its colour by distance, the swell (each wave fading
// out where it spans under a few pixels) changing the sky's Fresnel reflection in it, and the sun's glint. `pixel` is the view tangent one pixel spans.
vec3 seaAlong(vec3 eye, vec3 d, float pixel, vec3 horizon, vec3 zenith, vec3 sunColour, vec3 sun) {
    vec4 near = params.skySea[0];
    vec4 deep = params.skySea[1];
    vec4 light = params.skySea[2];
    float t = eye.y / -d.y;
    vec2 at = eye.xz + d.xz * t;
    float distance = length(at - eye.xz);
    vec3 colour = mix(near.rgb, deep.rgb, smoothstep(near.w, deep.w, distance));
    colour = mix(colour, horizon, sqrt(clamp(distance / light.x, 0.0, 1.0)));
    // A pixel's footprint along the ray, stretched as the ray grazes the plane.
    float footprint = t * pixel / max(-d.y, 0.002);
    vec2 slope = vec2(0.0);
    for (int i = 0; i < kRecordSkyWaves; i++) {
        vec4 wave = params.skyWaves[i];
        float k = length(wave.xy);
        float keep = exp(-0.5 * (k * footprint) * (k * footprint));
        slope += wave.xy / max(k, 1e-6) * wave.z * keep * cos(dot(wave.xy, at) - wave.w);
    }
    vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));
    vec3 r = reflect(d, normal);
    r.y = abs(r.y);
    // The swell's reflection less the flat sea's, so the mean stays the colour by distance the title draws near the eye.
    vec3 mirror = vec3(d.x, -d.y, d.z);
    colour += 0.6 * (fresnelOf(normal, d) * skyAlong(r, horizon, zenith, sunColour, sun) -
                     fresnelOf(vec3(0.0, 1.0, 0.0), d) * skyAlong(mirror, horizon, zenith, sunColour, sun));
    return colour + sunColour * light.y * pow(max(dot(r, sun), 0.0), light.z);
}

void main() {
    op = v_info.x;
    S = params.plane.x;
    ivec2 target = ivec2(gl_FragCoord.xy);
    ivec2 p = target + params.plane.yz * S;
    vec2 screen = (vec2(p) + 0.5) / float(S) - vec2(skyWord(kSkyCentreX), skyWord(kSkyCentreY));
    vec3 v = vec3(screen / skyWord(kSkyFocal), 1.0);
    vec3 d = normalize(vec3(dot(skyVector(kSkyView), v), dot(skyVector(kSkyView + 3u), v),
                            dot(skyVector(kSkyView + 6u), v)));
    vec3 horizon = skyColour(kSkyHorizon);
    vec3 zenith = skyColour(kSkyZenith);
    vec3 sunColour = skyColour(kSkySunColour);
    vec3 sun = skyVector(kSkySun);
    vec3 sky = skyAlong(d, horizon, zenith, sunColour, sun);

    vec3 eye = skyVector(kSkyEye);
    float pixel = 1.0 / (skyWord(kSkyFocal) * float(S));
    vec3 colour = sky;
    if (d.y < 0.0 && eye.y > 0.0 && params.skySea[2].x > 0.0) {
        colour = seaAlong(eye, d, pixel, horizon, zenith, sunColour, sun);
    }
    // The nearest two puffs a ray meets, the farther composited first.
    // Matte white toward the sun, a lavender grey from the sky's own colours away from it.
    vec3 lit = mix(vec3(255.0), sunColour, 0.15);
    vec3 shade = mix(vec3(255.0), mix(horizon, zenith, 0.5), 0.4) * 0.9;
    PuffHit nearest = PuffHit(-1.0, 0.0, vec3(0.0));
    PuffHit behind = nearest;
    for (int i = 0; i < kRecordSkyPuffs; i++) {
        vec4 puff = params.skyPuffs[i];
        if (puff.w <= 0.0) {
            continue;
        }
        PuffHit hit = puffHit(eye, d, puff, params.skyShapes[i], pixel);
        if (hit.cover <= 0.0) {
            continue;
        }
        if (nearest.cover <= 0.0 || hit.t < nearest.t) {
            behind = nearest;
            nearest = hit;
        } else if (behind.cover <= 0.0 || hit.t < behind.t) {
            behind = hit;
        }
    }
    for (int layer = 0; layer < 2; layer++) {
        PuffHit hit = layer == 0 ? behind : nearest;
        if (hit.cover <= 0.0) {
            continue;
        }
        // Wrapped light, so the sides a low sun's light grazes still read white.
        float light = smoothstep(0.0, 1.0, clamp(dot(hit.normal, sun) * 0.6 + 0.55, 0.0, 1.0));
        vec3 c = mix(shade, lit, light);
        // Low puffs sink a little into the horizon's haze.
        c = mix(sky, c, 0.8 + 0.2 * smoothstep(0.0, 0.1, d.y));
        colour = mix(colour, c, hit.cover);
    }
    colour += kBayer[(target.y & 3) * 4 + (target.x & 3)] * 0.5;
    uint maskSet = (v_op.x & kOpMaskSet) != 0u ? 0x8000u : 0u;
    write((pack(clamp(colour, vec3(0.0), vec3(255.0))) & 0x7FFFu) | maskSet);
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
        fore = shadowed(fore, ivec2(gl_FragCoord.xy) + params.plane.yz * params.plane.x);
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
    // A crop canvas shows every row; a transfer's op carries the image's field weave.
    if ((flags & kOpSkipRows) != 0u && v_info.z == kMappingPlane &&
        uint(native(p).y & 1) == ((flags & kOpSkipParity) != 0u ? 1u : 0u)) {
        discard;
    }
    bool maskCheck = (flags & kOpMaskCheck) != 0u;
    // Only a blend or a mask test reads the target (RecordRasterizer runs every other op through pipelines that never
    // fetch it, so on Metal they keep the GPU's free ordering and hidden-surface removal).
    uint dst = 0u;
    if ((flags & (kOpSemi | kOpMaskCheck)) != 0u) {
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
        fore = shadowed(fore, p);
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
