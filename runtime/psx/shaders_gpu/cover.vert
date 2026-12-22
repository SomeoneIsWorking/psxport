#version 450
#extension GL_GOOGLE_include_directive : require
// Ground cover (present::GroundCover): three vertices a candidate triangle of a run of consecutive kShapeCover shapes,
// numbered on through the plan's (render::RecordCover), each projected here through its shape's view, with
// record.vert's outputs so record.frag shades it as a record triangle of its group's op. A triangle its shape does not
// draw (its first corner outside the shape's depths, a corner nearer than the view's nearest, or faded out) collapses
// to a point.
#include "record_op.glsl"
struct Corner {
    vec3 base;   // world
    uint colour; // 0xBBGGRR
    vec3 rise;
    uint texel; // v << 8 | u
};
struct Triangle {
    vec3 anchor; // world
    float whole; // the share of reach it is whole to
    float gone;  // the share it is gone at
    uint group;  // its texture group
    uvec2 unused;
    Corner corners[3];
};
layout(std430, set = 0, binding = 0) readonly buffer Ops { uint ops[]; };
layout(std430, set = 0, binding = 1) readonly buffer Triangles { Triangle triangles[]; };
// target.coverDraws draws (RecordCover::Draw), kCoverDrawWords words each: the camera of its shape's view (view =
// rows . world + w), its focal, centre and nearest, eye and reach, the map to target pixels, its first-corner depths
// [x, y) with its first cell and cell count, then its first op, mapping and first candidate triangle. Then the views'
// cells, two a word: each its first triangle and the view-wide index its triangles start at.
layout(std430, set = 0, binding = 2) readonly buffer CoverDraws { uvec4 coverWords[]; };
// record.vert's Target, with the draws' count.
layout(set = 1, binding = 0) uniform Target {
    vec2 size;
    uint coverDraws;
} target;
layout(location = 0) flat out uvec4 v_info;
layout(location = 1) noperspective out vec3 v_colour;
layout(location = 2) noperspective out vec2 v_uv;
layout(location = 3) flat out uint v_texels;
layout(location = 4) flat out uvec4 v_op;
layout(location = 5) flat out uvec4 v_window;
layout(location = 6) flat out ivec4 v_sprite;
layout(location = 7) noperspective out float v_w;
layout(location = 8) noperspective out float v_trueDepth;
layout(location = 9) flat out uvec4 v_colourRG; // record.vert's, unused: a cover's colour is its corners'
layout(location = 10) flat out uvec4 v_colourB;
vec4 coverVec(uint word) {
    return uintBitsToFloat(coverWords[word]);
}
uvec2 coverCell(uint cell) {
    uvec4 pair = coverWords[target.coverDraws * uint(kCoverDrawWords) + cell / 2u];
    return (cell & 1u) != 0u ? pair.zw : pair.xy;
}
void main() {
    uint index = uint(gl_VertexIndex) / 3u;
    uint corner = uint(gl_VertexIndex) % 3u;
    // Its shape's draw: the last whose first triangle is at or before it.
    uint low = 0u;
    uint high = target.coverDraws;
    while (high - low > 1u) {
        uint mid = (low + high) / 2u;
        if (coverWords[mid * uint(kCoverDrawWords) + 7u].z <= index) {
            low = mid;
        } else {
            high = mid;
        }
    }
    uint draw = low * uint(kCoverDrawWords);
    vec4 view = coverVec(draw + 3u);
    vec4 eye = coverVec(draw + 4u);
    vec4 map = coverVec(draw + 5u);
    uvec4 depthWord = coverWords[draw + 6u];
    vec2 depths = uintBitsToFloat(depthWord.xy);
    uvec4 run = coverWords[draw + 7u];
    // The cell of its run holding it: the last whose start is at or before it.
    low = depthWord.z;
    high = depthWord.z + depthWord.w;
    uint at = coverCell(low).y + index - run.z;
    while (high - low > 1u) {
        uint mid = (low + high) / 2u;
        if (coverCell(mid).y <= at) {
            low = mid;
        } else {
            high = mid;
        }
    }
    uvec2 cell = coverCell(low);
    Triangle t = triangles[cell.x + at - cell.y];
    float reach = eye.w;
    float grown = clamp((t.gone * reach - distance(t.anchor, eye.xyz)) / ((t.gone - t.whole) * reach), 0.0, 1.0);
    vec3 v[3];
    bool drawn = grown > 0.0;
    vec4 wind = coverVec(draw + 8u);
    vec4 bend = coverVec(draw + 9u);
    // A foot parts the blades near it: the strongest foot's lean away from it and sink, by distance across the ground.
    vec2 lean = vec2(0.0);
    float sink = 0.0;
    float strongest = 0.0;
    for (int f = 0; f < kCoverFeet; f++) {
        vec4 foot = coverVec(draw + 10u + uint(f));
        vec2 away = t.anchor.xz - foot.xz;
        // A foot well above the lawn parts nothing.
        float near = foot.w * clamp(1.0 - length(away) / bend.x, 0.0, 1.0) *
                     clamp(1.0 - abs(foot.y - t.anchor.y) / bend.x, 0.0, 1.0);
        if (near > strongest) {
            strongest = near;
            lean = normalize(away + vec2(1.0e-4)) * near;
        }
    }
    sink = strongest * bend.z;
    // The sway: two waves across the lawn, along its x and z.
    vec2 sway = vec2(sin(wind.x + t.anchor.x * 0.011 + t.anchor.z * 0.007),
                     sin(wind.x * 0.8 + t.anchor.z * 0.013 - t.anchor.x * 0.005 + 1.7)) * wind.y;
    for (int c = 0; c < 3; c++) {
        vec3 rise = t.corners[c].rise * grown;
        // Only a tip moves: its height decides how far.
        float height = rise.y;
        vec3 push = vec3(sway.x + lean.x * bend.y, 0.0, sway.y + lean.y * bend.y) * height;
        rise += push;
        rise.y *= 1.0 - sink;
        vec4 world = vec4(t.corners[c].base + rise, 1.0);
        v[c] = vec3(dot(coverVec(draw), world), dot(coverVec(draw + 1u), world), dot(coverVec(draw + 2u), world));
        drawn = drawn && v[c].z >= view.w;
    }
    drawn = drawn && v[0].z >= depths.x && v[0].z < depths.y;
    v_info = uvec4(run.x + t.group, 0u, run.y, kShapeTriangle);
    uint op = v_info.x * kRecordOpWords;
    v_op = uvec4(ops[op + kOpFlags], ops[op + kOpColour], ops[op + kOpClut], 0u);
    v_window = uvec4(ops[op + kOpWindowXAnd], ops[op + kOpWindowXAdd], ops[op + kOpWindowYAnd], ops[op + kOpWindowYAdd]);
    v_sprite = ivec4(0);
    v_colourRG = uvec4(0u);
    v_colourB = uvec4(0u);
    if (!drawn) {
        gl_Position = vec4(-2.0, -2.0, 0.0, 1.0);
        v_colour = vec3(0.0);
        v_uv = vec2(0.0);
        v_texels = 0u;
        v_w = 1.0;
        v_trueDepth = 0.0;
        return;
    }
    // The texels it samples: from its corners' lowest to one short of their highest (RecordShape::texels).
    uvec3 texel = uvec3(t.corners[0].texel, t.corners[1].texel, t.corners[2].texel);
    uvec3 us = texel & 0xFFu;
    uvec3 vs = (texel >> 8u) & 0xFFu;
    uint uLow = min(us.x, min(us.y, us.z));
    uint uHigh = max(us.x, max(us.y, us.z));
    uint vLow = min(vs.x, min(vs.y, vs.z));
    uint vHigh = max(vs.x, max(vs.y, vs.z));
    uHigh -= uHigh > uLow ? 1u : 0u;
    vHigh -= vHigh > vLow ? 1u : 0u;
    v_texels = uLow | (uHigh << 8u) | (vLow << 16u) | (vHigh << 24u);
    vec3 p = v[corner];
    vec2 screen = view.x * p.xy / p.z + view.yz;
    vec2 pixel = screen * map.x + map.yz;
    float w = 1.0 / p.z;
    // Offscreen targets are Y-up; depth is 1/z (record.vert).
    // A tested run's depth is brought nearer as the model it stands before is (present::CoverRun).
    gl_Position = vec4(pixel.x / target.size.x * 2.0 - 1.0,
                       -(pixel.y / target.size.y * 2.0 - 1.0),
                       map.w > 0.0 ? 1.0 / max(p.z - map.w, 1.0) : w,
                       1.0);
    uint bits = texel[corner];
    v_uv = vec2(float(bits & 0xFFu), float((bits >> 8u) & 0xFFu)) * w;
    v_w = w;
    v_trueDepth = w;
    uint colour = t.corners[corner].colour;
    v_colour = vec3(float(colour & 0xFFu), float((colour >> 8u) & 0xFFu), float((colour >> 16u) & 0xFFu));
}
