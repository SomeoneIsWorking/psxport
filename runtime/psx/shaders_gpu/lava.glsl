// The lava of a Lava op (present::LavaShade): cooler skin lying on brighter melt, drawn from noise on its ground.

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

float lavaLayer(ivec3 cell, vec2 w, uint seed) {
    return mix(mix(lavaHash(cell, seed), lavaHash(cell + ivec3(1, 0, 0), seed), w.x),
               mix(lavaHash(cell + ivec3(0, 1, 0), seed), lavaHash(cell + ivec3(1, 1, 0), seed), w.x), w.y);
}

// When a Lava op is drawn: whole ticks and the share of the next.
struct LavaTime {
    uint tick;
    float share;
};

// Smooth noise at `place` (pattern tiles) with `size` lattice points a tile, turned by `turn`, that becomes another in
// 1 / `pace` ticks while it scrolls a tile along z in 64. How far the ticks took it is counted in 65536ths of a lattice
// step, so it moves as evenly after hours as at the start.
float lavaNoise(vec2 place, float size, float turn, float pace, uint seed, LavaTime time) {
    float c = cos(turn);
    float s = sin(turn);
    vec3 pitch = round(vec3(vec2(-s, c) * size / 64.0, pace) * 65536.0);
    ivec3 gone = ivec3(pitch) * int(time.tick);
    vec3 q = vec3(vec2(place.x * c - place.y * s, place.x * s + place.y * c) * size, 0.0) +
             (vec3(gone & 0xFFFF) + pitch * time.share) / 65536.0;
    vec3 whole = floor(q);
    vec3 f = q - whole;
    ivec3 cell = ivec3(whole) + (gone >> 16);
    vec2 w = f.xy * f.xy * f.xy * (f.xy * (f.xy * 6.0 - 15.0) + 10.0);
    return mix(lavaLayer(cell, w, seed), lavaLayer(cell + ivec3(0, 0, 1), w, seed), f.z * f.z * (3.0 - 2.0 * f.z));
}

// How much of a shape `size` lattice points a tile is kept where a pixel spans `span` tiles.
float lavaKept(float size, float span) { return 1.0 - smoothstep(0.45, 1.0, span * size); }

// The large shapes' heat at `place`, 0 dark to 1 bright, in the shares and sizes of Tomba! 2's eight lava
// pictures, scrolling at their pace. They change slower than the pictures do, whose shapes have no edges to follow.
float lavaHeat(vec2 place, float span, LavaTime time) {
    float sum = lavaNoise(place, 3.9, 0.3, 0.045, 1u, time) * lavaKept(3.9, span) +
                0.72 * lavaNoise(place, 7.9, 0.9, 0.055, 2u, time) * lavaKept(7.9, span) +
                0.4 * lavaNoise(place, 16.1, 1.5, 0.065, 3u, time) * lavaKept(16.1, span);
    sum = clamp(sum, -0.74, 0.74);
    return clamp(7.67 + sum * (16.2 + sum * (1.75 - 8.36 * sum)), 0.0, 15.5) / 15.5;
}

// Ridged noise: bright creases (1) with dark between (0), finer creases gathering on the coarser ones.
float lavaCreases(vec2 place, float span, float size, uint seed, LavaTime time) {
    float sum = 0.0;
    float carry = 1.0;
    float strength = 0.55;
    for (uint octave = 0u; octave < 5u; octave++) {
        float kept = lavaKept(size, span);
        if (kept <= 0.0) {
            break;
        }
        float crease = 1.0 - min(abs(lavaNoise(place, size, 0.7 * float(octave) + 0.4, 0.012, seed + octave, time)) * 3.4, 1.0);
        crease *= crease * carry;
        sum += strength * crease * kept;
        carry = clamp(crease * 1.8, 0.0, 1.0);
        size *= 2.07;
        strength *= 0.62;
    }
    return sum;
}

// The skin's height at `place`, about -1 to 1: lumps with finer grain on them.
float lavaRelief(vec2 place, float span, LavaTime time) {
    return 1.2 * lavaNoise(place, 15.0, 0.2, 0.01, 50u, time) * lavaKept(15.0, span) +
           lavaNoise(place, 31.0, 0.9, 0.01, 51u, time) * lavaKept(31.0, span) +
           0.6 * lavaNoise(place, 66.0, 1.6, 0.01, 52u, time) * lavaKept(66.0, span) +
           0.35 * lavaNoise(place, 139.0, 2.6, 0.01, 53u, time) * lavaKept(139.0, span);
}

// The colour at `place`. `under` is how far the eye's line runs along the ground, in tiles, while it sinks one tile.
// `strength`: 0 the large shapes alone; to 1 skin, creases and hot cores come in; from 1 to 2 the skin hardens to rock,
// lit by the melt around it, and the melt runs hotter.
vec3 lavaColour(vec2 place, vec2 under, float span, LavaTime time, float strength, vec3 dark, vec3 middle, vec3 bright) {
    float detail = min(strength, 1.0);
    float rock = clamp(strength - 1.0, 0.0, 1.0);
    // The surface flows: a slow swell folds the grain, which itself hardly changes.
    vec2 swell = vec2(lavaNoise(place, 3.1, 0.9, 0.012, 21u, time), lavaNoise(place, 3.1, 2.1, 0.012, 22u, time));
    vec2 bent = place + 0.2 * swell;
    vec2 curl = vec2(lavaNoise(bent, 8.3, 0.2, 0.014, 23u, time), lavaNoise(bent, 8.3, 1.7, 0.014, 24u, time));
    vec2 folded = place + 0.35 * swell + 0.1 * curl;

    float over = lavaHeat(place, span, time);
    float creases = lavaCreases(folded, span, 7.0, 31u, time);
    // Rock is folded less than skin: it breaks instead.
    vec2 grain = mix(folded, place + 0.04 * swell, rock);
    float relief = lavaRelief(grain, span, time);
    // Where the skin is thin its creases glow, and join the melt they lead to; its edge is torn.
    float open = over + (creases - 0.30) * mix(0.6, 0.95, rock) * detail - relief * mix(0.22, 0.3, rock) * detail;
    float soft = mix(0.045, 0.03, rock) + 0.5 * smoothstep(0.004, 0.05, span);
    float edge = mix(0.40, 0.43, rock);
    float skin = 1.0 - smoothstep(-soft, soft, open - edge);
    float near = smoothstep(-0.35, 0.0, open - edge); // 1 beside the melt

    // The melt lies under the skin, seen past its edge: its own currents, deeper.
    vec2 sunk = under * mix(0.025, 0.045, rock);
    float melt = lavaHeat(place + sunk, span, time);
    float currents = lavaCreases(folded + sunk, span, 11.0, 41u, time);
    float meltHeat = 0.30 + melt * 0.62 + (currents - 0.25) * 0.75 * detail + 0.16 * rock;
    // Darker right under the skin's edge, which stands over it.
    meltHeat *= 1.0 - 0.45 * rock * (1.0 - smoothstep(0.0, 0.10, open - edge));

    // The skin is lit by the melt beside it: dark, with its crests catching the light.
    float skinHeat = over * 0.5 + (max(creases - 0.12, 0.0) * 0.5 - relief * (0.12 + 0.55 * near) + 0.10 * near) * detail;

    float worked = min(strength * 1.6, 1.0);
    float heat = clamp(mix(over, mix(meltHeat, skinHeat, skin), worked), 0.0, 1.5);
    vec3 colour = heat < 0.5 ? mix(dark, middle, heat * 2.0) : mix(middle, bright, min(heat * 2.0 - 1.0, 1.0));
    // The hottest cores go a little past the brightest red.
    float core = smoothstep(mix(0.95, 0.88, rock), 1.4, heat) * (1.0 - skin) * detail;
    colour += vec3(7.0, mix(120.0, 140.0, rock), mix(14.0, 20.0, rock)) * core;
    if (rock > 0.0) {
        // Rock: its slopes toward the eye catch the melt's red, its tops stay dark.
        vec2 step = -under / max(length(under), 1.0e-6) * max(0.006, span);
        float slope = clamp((relief - lavaRelief(grain + step, span, time)) * 1.6, -1.0, 1.0);
        vec3 ash = vec3(44.0, 17.0, 14.0) * (0.55 + 0.6 * relief + 0.5 * slope);
        vec3 lit = vec3(205.0, 26.0, 6.0) * (near * near * (0.38 + 0.85 * max(slope, 0.0)) + 0.05 + 0.2 * max(slope, 0.0));
        vec3 seams = vec3(230.0, 32.0, 4.0) * smoothstep(0.55, 0.95, creases) * (0.25 + 0.75 * near);
        colour = mix(colour, max(ash, 0.0) + lit + seams, skin * rock);
    }
    return colour;
}
