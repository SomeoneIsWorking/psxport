// A triangle's colour as the console steps it (RecordShape::colours): each channel's two words hold its value at the
// shape's first pixel, counted from kColourFloor, and its steps a pixel right and down, 2^-12 channel units, modulo
// 2^kColourPlaneBits as the console's 8.24 sum wraps at 2^32.
// A perspective-correct triangle's words hold the channel's values at its three corners instead.
const uint kColourMask = (1u << kColourPlaneBits) - 1u;
// Set by record.vert on the last word of a shape whose every pixel takes its colour from the sum (record.frag).
const uint kColourSummed = 0x80000000u;

// The channel's steps right and down, signed.
ivec2 colourSteps(uvec2 words) {
    uint right = (words.x >> kColourPlaneBits) | ((words.y << (32 - kColourPlaneBits)) & kColourMask);
    uint down = (words.y >> (2 * kColourPlaneBits - 32)) & kColourMask;
    return ivec2(int(right << (32 - kColourPlaneBits)), int(down << (32 - kColourPlaneBits))) >> (32 - kColourPlaneBits);
}

// A perspective-correct triangle's channel at each corner, channel units.
vec3 colourCorners(uvec2 words) {
    uint second = (words.x >> kColourPlaneBits) | ((words.y << (32 - kColourPlaneBits)) & kColourMask);
    uint third = (words.y >> (2 * kColourPlaneBits - 32)) & kColourMask;
    return vec3(words.x & kColourMask, second, third) / 4096.0;
}

// The channel's value at the pixel `d` right and down of the shape's first, 2^-12 channel units: exact from
// kColourFloor up to 2^kColourPlaneBits of them.
int colourAt(uvec2 words, ivec2 d) {
    ivec2 steps = colourSteps(words);
    uint sum = (words.x & kColourMask) + uint(steps.x) * uint(d.x) + uint(steps.y) * uint(d.y);
    return int(sum & kColourMask) + (kColourFloor << 12);
}
