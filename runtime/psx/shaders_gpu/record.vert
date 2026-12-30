#version 450
#extension GL_GOOGLE_include_directive : require
// Record rasterizer: six vertices per RecordShape. A rect draws as two triangles; a triangle draws through its three
// corners, its last three vertices collapsed onto the third so they cover nothing. A draw of smooth shapes takes
// target.smoothVertices a shape: three a sub-triangle of its patch (RecordPatch).
// RECORD_TRUE_DEPTH: tested at its true depth, without its draw site's sort bias.
#include "record_op.glsl"
#include "record_colour.glsl"
struct Shape {
    ivec4 rect;        // x0, y0, x1, y1 in target pixels, half open; a triangle's bounds
    uvec4 info;        // op index, param, mapping (RecordMapping), kind (RecordShapeKind)
    vec4 corners[3];   // a triangle's corners: x, y in target pixels, u, v texel interpolants
    uvec2 colours[3];  // r, g, b as the console steps them from the first pixel (record_colour.glsl)
    uvec2 texels;      // the texels a textured triangle samples (RecordShape::texels); bit 0 perspective-correct, a patch above
    vec4 depths;       // a depth-tested triangle's 1/z at its corners, then how much nearer than its vertices that lies
};
layout(std430, set = 0, binding = 0) readonly buffer Shapes { Shape shapes[]; };
layout(std430, set = 0, binding = 1) readonly buffer Ops { uint ops[]; };
// A smooth shape's cubic patch (RecordPatch): view-space control points (corners, w their nearer; each edge's near its
// start then its end; the centre), the projection to target pixels, and each edge's segments | reversed << 16 then the
// patch's level.
struct Patch {
    vec4 points[10];
    vec4 projection;
    uvec4 edges;
};
layout(std430, set = 0, binding = 2) readonly buffer Patches { Patch patches[]; };
layout(set = 1, binding = 0) uniform Target {
    vec2 size;
    uint unused;
    uint smoothVertices; // vertices a shape in a draw of smooth shapes; 0: six
} target;
layout(location = 0) flat out uvec4 v_info;
layout(location = 1) noperspective out vec3 v_colour;
layout(location = 2) noperspective out vec2 v_uv;
layout(location = 3) flat out uint v_texels;
// The op words every fragment reads, read here once a vertex rather than from the buffer every fragment.
layout(location = 4) flat out uvec4 v_op;     // kOpFlags, kOpColour, kOpClut
layout(location = 5) flat out uvec4 v_window; // kOpWindowXAnd, XAdd, YAnd, YAdd
// A sprite's texel at native pixel m: (x + m.x * du, y + m.y * dv) mod 256, du and dv -1 when flipped; zw its place
// past its whole pixel (kOpShiftX, kOpShiftY), target pixels.
layout(location = 6) flat out ivec4 v_sprite;
// 1/z for a perspective-correct triangle, whose v_uv and v_colour then carry their values over z; 1 otherwise.
layout(location = 7) noperspective out float v_w;
// A depth-tested triangle's true 1/z, without its draw site's sort bias.
layout(location = 8) noperspective out float v_trueDepth;
// A triangle's RecordShape::colours r, g, then b and its first pixel (record_colour.glsl).
layout(location = 9) flat out uvec4 v_colourRG;
layout(location = 10) flat out uvec4 v_colourB;
// The colour at corner c's place, channel units: the console's value at its pixel, stepped on to the place.
vec3 cornerColour(Shape q, int c) {
    if ((q.texels.y & 1u) != 0u) {
        return vec3(colourCorners(q.colours[0])[c], colourCorners(q.colours[1])[c], colourCorners(q.colours[2])[c]);
    }
    vec2 p = q.corners[c].xy;
    ivec2 pixel = ivec2(floor(p));
    vec2 past = p - vec2(pixel) - 0.5;
    vec3 colour;
    for (int n = 0; n < 3; n++) {
        vec2 steps = vec2(colourSteps(q.colours[n]));
        colour[n] = (float(colourAt(q.colours[n], pixel - q.rect.xy)) + dot(steps, past)) / 4096.0;
    }
    return colour;
}

// Corner c's place, 1/z and interpolants.
void triangleCorner(Shape q, int c, out vec2 p, out float depth) {
    p = q.corners[c].xy;
    depth = q.depths[c];
    v_uv = q.corners[c].zw;
    v_colour = cornerColour(q, c);
    if ((q.texels.y & 1u) != 0u) {
        v_w = depth;
        v_uv *= depth;
        v_colour *= depth;
    }
}

// The point of edge e (corner e to corner e + 1) k of its n segments along, evaluated from its lower welded vertex
// whichever face asks, so both faces of a welded edge place it bit for bit.
vec3 edgePoint(Patch surface, int e, uint k, uint n) {
    vec3 a = surface.points[e].xyz;
    vec3 b = surface.points[(e + 1) % 3].xyz;
    vec3 nearA = surface.points[3 + 2 * e].xyz;
    vec3 nearB = surface.points[4 + 2 * e].xyz;
    if ((surface.edges[e] >> 16) != 0u) {
        vec3 t = a; a = b; b = t;
        t = nearA; nearA = nearB; nearB = t;
        k = n - k;
    }
    float s = float(k) / float(n);
    float r = 1.0 - s;
    precise vec3 point = a * (r * r * r) + nearA * (3.0 * r * r * s) + nearB * (3.0 * r * s * s) + b * (s * s * s);
    return point;
}

// Corner `k` of sub-triangle `sub` of a level-L grid, in steps towards corners 1 and 2: each row j holds L - j
// upward sub-triangles, then L - j - 1 downward ones.
ivec2 gridPoint(uint sub, uint k, uint L) {
    uint j = 0u;
    uint before = 0u;
    while (j + 1u < L && sub >= before + 2u * (L - j) - 1u) {
        before += 2u * (L - j) - 1u;
        j++;
    }
    uint t = sub - before;
    if (t < L - j) {
        int i = int(t);
        return k == 0u ? ivec2(i, j) : k == 1u ? ivec2(i + 1, j) : ivec2(i, j + 1);
    }
    int i = int(t - (L - j));
    return k == 0u ? ivec2(i + 1, j) : k == 1u ? ivec2(i + 1, j + 1) : ivec2(i, j + 1);
}

// Vertex `index` of a smooth shape: on the patch's surface, its interpolants those of the flat triangle's point it
// rose from: each corner weighted by its share, times its depth where they are linear on screen as the console's walk.
void smoothCorner(Shape q, uint index, out vec2 p, out float depth) {
    Patch surface = patches[q.texels.y >> 1];
    uint L = surface.edges.w;
    uint sub = index / 3u;
    if (sub >= L * L) {
        triangleCorner(q, 0, p, depth); // past this patch's level: collapsed
        return;
    }
    ivec2 g = gridPoint(sub, index % 3u, L);
    int steps[3] = int[3](int(L) - g.x - g.y, g.x, g.y);
    // A point on an edge lies on one of that edge's own segments: edge e starts at corner e, `steps[e + 2]` is 0 on it
    // and `steps[e + 1]` counts from its start.
    vec3 share;
    vec3 point;
    bool placed = false;
    for (int e = 0; e < 3 && !placed; e++) {
        if (steps[(e + 2) % 3] != 0) {
            continue;
        }
        uint n = surface.edges[e] & 0xFFFFu;
        uint k = (2u * uint(steps[(e + 1) % 3]) * n + L) / (2u * L);
        if (k == 0u || k == n) {
            triangleCorner(q, k == 0u ? e : (e + 1) % 3, p, depth);
            return;
        }
        float s = float(k) / float(n);
        share = vec3(0.0);
        share[e] = 1.0 - s;
        share[(e + 1) % 3] = s;
        point = edgePoint(surface, e, k, n);
        placed = true;
    }
    if (!placed) {
        share = vec3(steps[0], steps[1], steps[2]) / float(L);
        float w = share.x;
        float u = share.y;
        float v = share.z;
        point = surface.points[0].xyz * (w * w * w) + surface.points[1].xyz * (u * u * u) +
                surface.points[2].xyz * (v * v * v) + 3.0 * (surface.points[3].xyz * (w * w * u) +
                surface.points[4].xyz * (w * u * u) + surface.points[5].xyz * (u * u * v) +
                surface.points[6].xyz * (u * v * v) + surface.points[7].xyz * (v * v * w) +
                surface.points[8].xyz * (v * w * w)) + surface.points[9].xyz * (6.0 * u * v * w);
    }
    p = point.xy / point.z * surface.projection.x + surface.projection.yz;
    vec3 weight = share * vec3(surface.points[0].z, surface.points[1].z, surface.points[2].z);
    weight /= weight.x + weight.y + weight.z;
    depth = 0.0;
    if (q.depths.x > 0.0) {
        float sortZ = point.z - dot(share, vec3(surface.points[0].w, surface.points[1].w, surface.points[2].w));
        depth = sortZ > 0.0 ? 1.0 / sortZ : dot(weight, q.depths.xyz);
    }
    if ((q.texels.y & 1u) != 0u) {
        weight = share * depth;
        v_w = depth;
    }
    v_uv = weight.x * q.corners[0].zw + weight.y * q.corners[1].zw + weight.z * q.corners[2].zw;
    v_colour = weight.x * cornerColour(q, 0) + weight.y * cornerColour(q, 1) + weight.z * cornerColour(q, 2);
}

void main() {
    uint perShape = target.smoothVertices == 0u ? 6u : target.smoothVertices;
    Shape q = shapes[uint(gl_VertexIndex) / perShape];
    int corner = int(uint(gl_VertexIndex) % perShape);
    vec2 p;
    float depth = 0.0;
    v_colour = vec3(0.0);
    v_uv = vec2(0.0);
    v_w = 1.0;
    v_trueDepth = 0.0;
    v_colourRG = uvec4(0u);
    v_colourB = uvec4(0u);
    if (q.info.w == kShapeTriangle || q.info.w == kShapeSmooth) {
        // A flat triangle's every pixel takes the console's sum; a perspective-correct one and a patch's sub-triangles
        // their corners' colours.
        bool summed = (q.texels.y & 1u) == 0u && (q.info.w == kShapeTriangle || target.smoothVertices == 0u);
        v_colourRG = uvec4(q.colours[0], q.colours[1]);
        v_colourB = uvec4(q.colours[2].x, q.colours[2].y | (summed ? kColourSummed : 0u), uvec2(q.rect.xy));
        if (q.info.w == kShapeSmooth && target.smoothVertices != 0u) {
            smoothCorner(q, uint(corner), p, depth);
        } else {
            triangleCorner(q, min(corner, 2), p, depth);
        }
        v_trueDepth = depth > 0.0 ? 1.0 / (1.0 / depth + q.depths.w) : 0.0;
    } else if (q.info.w == kShapeCover) {
        // cover.vert draws its triangles; here it covers nothing (a depth group's marks may span it).
        p = vec2(q.rect.xy);
    } else {
        bool right = corner == 1 || corner == 3 || corner == 4;
        bool bottom = corner == 2 || corner == 4 || corner == 5;
        p = vec2(right ? q.rect.z : q.rect.x, bottom ? q.rect.w : q.rect.y);
    }
    // Offscreen targets are Y-up: row 0 is NDC +1. Depth is 1/z, nearer larger, linear on screen as the hardware
    // interpolates it; the pipelines clamp it rather than clip, so z under 1 tests as 1.
#ifdef RECORD_TRUE_DEPTH
    depth = v_trueDepth;
#endif
    gl_Position = vec4(p.x / target.size.x * 2.0 - 1.0, -(p.y / target.size.y * 2.0 - 1.0), depth, 1.0);
    v_info = q.info;
    uint at = q.info.x * kRecordOpWords;
    v_op = uvec4(ops[at + kOpFlags], ops[at + kOpColour], ops[at + kOpClut], 0u);
    v_window = uvec4(ops[at + kOpWindowXAnd], ops[at + kOpWindowXAdd], ops[at + kOpWindowYAnd], ops[at + kOpWindowYAdd]);
    v_texels = q.texels.x;
    int du = (v_op.x & kOpFlipX) != 0u ? -1 : 1;
    int dv = (v_op.x & kOpFlipY) != 0u ? -1 : 1;
    v_sprite = ivec4(int(ops[at + kOpSourceX]) - int(ops[at + kOpOriginX]) * du,
                     int(ops[at + kOpSourceY]) - int(ops[at + kOpOriginY]) * dv,
                     int(ops[at + kOpShiftX]),
                     int(ops[at + kOpShiftY]));
}
