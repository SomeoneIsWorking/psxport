// The lava of a Lava op (present::LavaShade): rock lying on brighter melt, drawn from noise on its ground.

// The noise's lattice (render::LavaLattice): 128 x 128 points a layer and 32 layers, eight across and four down. A texel holds
// its point's value and those of the points right of it, below it and both, so one read gives a cell's face. Working the
// values out here, by integer products, was nine tenths of the lava's cost.
#define u_lavaLattice u_outlineIndices

vec4 lavaFace(ivec2 at, int layer) {
    layer &= 31;
    return texelFetch(u_lavaLattice, (at & 127) + ivec2(layer & 7, layer >> 3) * 128, 0) - 0.5;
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
    // Each seed is its own place in the lattice, which repeats after 128 points: no two octaves share a turn and a size, so
    // what they add up to does not.
    ivec2 at = cell.xy + ivec2(seed * 53u, seed * 97u);
    int layer = cell.z + int(seed * 11u);
    vec4 values = mix(lavaFace(at, layer), lavaFace(at, layer + 1), f.z * f.z * (3.0 - 2.0 * f.z));
    vec2 row = mix(values.xz, values.yw, w.x);
    return mix(row.x, row.y, w.y);
}

// How much of a shape `size` lattice points a tile is kept where a pixel spans `span` tiles.
float lavaKept(float size, float span) { return 1.0 - smoothstep(0.45, 1.0, span * size); }

// lavaNoise by lavaKept, not worked out where nothing of it is kept.
float lavaShape(vec2 place, float span, float size, float turn, float pace, uint seed, LavaTime time) {
    float kept = lavaKept(size, span);
    return kept > 0.0 ? lavaNoise(place, size, turn, pace, seed, time) * kept : 0.0;
}

// The large shapes' heat at `place`, 0 dark to 1 bright, in the shares and sizes of Tomba! 2's eight lava
// pictures, scrolling at their pace. They change slower than the pictures do, whose shapes have no edges to follow.
float lavaHeat(vec2 place, float span, LavaTime time) {
    float sum = lavaShape(place, span, 3.9, 0.3, 0.045, 1u, time) +
                0.72 * lavaShape(place, span, 7.9, 0.9, 0.055, 2u, time) +
                0.4 * lavaShape(place, span, 16.1, 1.5, 0.065, 3u, time);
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

// The rock's height at `place`, about -1 to 1: lumps with finer grain on them.
float lavaRelief(vec2 place, float span, LavaTime time) {
    return 1.2 * lavaShape(place, span, 15.0, 0.2, 0.01, 50u, time) +
           lavaShape(place, span, 31.0, 0.9, 0.01, 51u, time) +
           0.6 * lavaShape(place, span, 66.0, 1.6, 0.01, 52u, time) +
           0.35 * lavaShape(place, span, 139.0, 2.6, 0.01, 53u, time);
}

// The colour at `place`. `under` is how far the eye's line runs along the ground, in tiles, while it sinks one tile.
vec3 lavaColour(vec2 place, vec2 under, float span, LavaTime time, vec3 dark, vec3 middle, vec3 bright) {
    // The surface flows: a slow swell folds the creases, and the rock on it a little.
    vec2 swell = vec2(lavaNoise(place, 3.1, 0.9, 0.012, 21u, time), lavaNoise(place, 3.1, 2.1, 0.012, 22u, time));
    vec2 bent = place + 0.2 * swell;
    vec2 curl = vec2(lavaNoise(bent, 8.3, 0.2, 0.014, 23u, time), lavaNoise(bent, 8.3, 1.7, 0.014, 24u, time));
    vec2 folded = place + 0.35 * swell + 0.1 * curl;

    float over = lavaHeat(place, span, time);
    float creases = lavaCreases(folded, span, 7.0, 31u, time);
    vec2 grain = place + 0.04 * swell;
    float relief = lavaRelief(grain, span, time);
    // Where the rock is thin its creases glow, and join the melt they lead to; its edge is torn.
    float open = over + (creases - 0.30) * 0.95 - relief * 0.3 - 0.43;
    float soft = 0.03 + 0.5 * smoothstep(0.004, 0.05, span);
    float rock = 1.0 - smoothstep(-soft, soft, open);
    float near = smoothstep(-0.35, 0.0, open); // 1 beside the melt

    vec3 colour = vec3(0.0);
    if (rock < 1.0) {
        // The melt lies under the rock, seen past its edge: its own currents, deeper.
        vec2 sunk = under * 0.045;
        float currents = lavaCreases(folded + sunk, span, 11.0, 41u, time);
        float melt = 0.46 + lavaHeat(place + sunk, span, time) * 0.62 + (currents - 0.25) * 0.75;
        // Darker right under the rock's edge, which stands over it.
        melt *= 1.0 - 0.45 * (1.0 - smoothstep(0.0, 0.10, open));
        // Toward the rock it cools.
        float cooled = over * 0.5 + max(creases - 0.12, 0.0) * 0.5 - relief * (0.12 + 0.55 * near) + 0.10 * near;
        float heat = clamp(mix(melt, cooled, rock), 0.0, 1.5);
        colour = heat < 0.5 ? mix(dark, middle, heat * 2.0) : mix(middle, bright, min(heat * 2.0 - 1.0, 1.0));
        // The hottest cores go a little past the brightest red.
        colour += vec3(7.0, 140.0, 20.0) * smoothstep(0.88, 1.4, heat) * (1.0 - rock);
    }
    if (rock > 0.0) {
        // Its slopes toward the eye catch the melt's red, its tops stay dark.
        vec2 step = -under / max(length(under), 1.0e-6) * max(0.006, span);
        float slope = clamp((relief - lavaRelief(grain + step, span, time)) * 1.6, -1.0, 1.0);
        vec3 ash = vec3(44.0, 17.0, 14.0) * (0.55 + 0.6 * relief + 0.5 * slope);
        vec3 lit = vec3(205.0, 26.0, 6.0) * (near * near * (0.38 + 0.85 * max(slope, 0.0)) + 0.05 + 0.2 * max(slope, 0.0));
        vec3 seams = vec3(230.0, 32.0, 4.0) * smoothstep(0.55, 0.95, creases) * (0.25 + 0.75 * near);
        colour = mix(colour, max(ash, 0.0) + lit + seams, rock);
    }
    return colour;
}
