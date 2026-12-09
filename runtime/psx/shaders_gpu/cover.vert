#version 450
#extension GL_GOOGLE_include_directive : require
// Ground cover (present::GroundCover): three vertices a triangle of one CoverRun, projected here through the run's
// view, with record.vert's outputs so record.frag shades it as a record triangle of its group's op. A triangle the run
// does not draw (its first corner outside the run's depth, a corner nearer than the view's nearest, or faded out)
// collapses to a point.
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
// Each cell of every view the record draws: its first triangle, and the run-wide index its triangles start at.
layout(std430, set = 0, binding = 2) readonly buffer Cells { uvec2 cells[]; };
layout(set = 1, binding = 0) uniform Target { vec4 size; } target;
layout(set = 1, binding = 1) uniform Cover {
    vec4 rows[3]; // the camera: view = rows . world + w
    vec4 view;    // focal, centre (drawing coordinates), nearest
    vec4 eye;     // xyz world, reach
    vec4 map;     // target pixel = drawing coordinate * x + (y, z); w unused
    vec4 depth;   // the run's first-corner view depths, [x, y)
    uvec4 run;    // its first cell, cell count, first op, mapping (RecordMapping)
} cover;
layout(location = 0) flat out uvec4 v_info;
layout(location = 1) noperspective out vec3 v_colour;
layout(location = 2) noperspective out vec2 v_uv;
layout(location = 3) flat out uint v_texels;
layout(location = 4) flat out uvec4 v_op;
layout(location = 5) flat out uvec4 v_window;
layout(location = 6) flat out ivec4 v_sprite;
layout(location = 7) noperspective out float v_w;
layout(location = 8) noperspective out float v_trueDepth;
void main() {
    uint index = uint(gl_VertexIndex) / 3u;
    int corner = gl_VertexIndex % 3;
    // The run's cell holding this triangle: the last whose start is at or before it.
    uint low = cover.run.x;
    uint high = cover.run.x + cover.run.y;
    uint at = cells[low].y + index;
    while (high - low > 1u) {
        uint mid = (low + high) / 2u;
        if (cells[mid].y <= at) {
            low = mid;
        } else {
            high = mid;
        }
    }
    Triangle t = triangles[cells[low].x + at - cells[low].y];
    float reach = cover.eye.w;
    float grown = clamp((t.gone * reach - distance(t.anchor, cover.eye.xyz)) / ((t.gone - t.whole) * reach),
                        0.0, 1.0);
    vec3 v[3];
    bool drawn = grown > 0.0;
    for (int c = 0; c < 3; c++) {
        vec4 world = vec4(t.corners[c].base + t.corners[c].rise * grown, 1.0);
        v[c] = vec3(dot(cover.rows[0], world), dot(cover.rows[1], world), dot(cover.rows[2], world));
        drawn = drawn && v[c].z >= cover.view.w;
    }
    drawn = drawn && v[0].z >= cover.depth.x && v[0].z < cover.depth.y;
    v_info = uvec4(cover.run.z + t.group, 0u, cover.run.w, kShapeTriangle);
    uint op = v_info.x * kRecordOpWords;
    v_op = uvec4(ops[op + kOpFlags], ops[op + kOpColour], ops[op + kOpClut], 0u);
    v_window = uvec4(ops[op + kOpWindowXAnd], ops[op + kOpWindowXAdd], ops[op + kOpWindowYAnd], ops[op + kOpWindowYAdd]);
    v_sprite = ivec4(0);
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
    vec2 screen = cover.view.x * p.xy / p.z + cover.view.yz;
    vec2 pixel = screen * cover.map.x + cover.map.yz;
    float w = 1.0 / p.z;
    // Offscreen targets are Y-up; depth is 1/z (record.vert).
    gl_Position = vec4(pixel.x / target.size.x * 2.0 - 1.0, -(pixel.y / target.size.y * 2.0 - 1.0), w, 1.0);
    uint bits = texel[corner];
    v_uv = vec2(float(bits & 0xFFu), float((bits >> 8u) & 0xFFu)) * w;
    v_w = w;
    v_trueDepth = w;
    uint colour = t.corners[corner].colour;
    v_colour = vec3(float(colour & 0xFFu), float((colour >> 8u) & 0xFFu), float((colour >> 16u) & 0xFFu));
}
