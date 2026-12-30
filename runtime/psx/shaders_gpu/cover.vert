#version 450
#extension GL_GOOGLE_include_directive : require
// Ground cover (present::GroundCover): an instance a tuft, a blade of it kCoverCurvedVertices vertices bent along its
// length, or three straight (numbered from kCoverStraight), with record.vert's outputs so record.frag shades it as a
// record triangle of the template's op.
//
// Everything about a blade but its tuft is hashed from the two, so it is the same every frame: where it stands, how
// high and wide it is, which way it leans and how far it arches, and the distance it goes at (CoverView::whole). A blade
// sinks into its root over the last of that distance and the ones left widen, so none comes or goes at once.
#include "record_op.glsl"
struct Tuft {
    vec4 root;   // world, spread
    uint slope;  // packSnorm2x16: the ground's climb along x and z
    float farLift; // how much higher the title's far mesh lies
    uint near;   // 0xBBGGRR
    uint far;    // 0xBBGGRR | height share << 24
};
layout(std430, set = 0, binding = 0) readonly buffer Ops { uint ops[]; };
layout(std430, set = 0, binding = 1) readonly buffer Tufts { Tuft tufts[]; };
// record.vert's Target.
layout(set = 1, binding = 0) uniform Target {
    vec2 size;
    uvec2 unused;
} target;
layout(set = 1, binding = 1) uniform View { // RecordCover's ViewUniform
    vec4 rows[3];
    vec4 view;   // focal, centre, nearest
    vec4 eye;    // world, unit
    vec4 map;    // drawing coordinate to target pixel
    vec4 reach;  // whole, bent, gone
    vec4 ground; // fade from, fade to, far from, far back
    vec4 motion; // sway phase and size, a foot's reach
    vec4 feet[kCoverFeet];
    uvec4 draw;  // op, mapping
} view;
layout(location = 0) flat out uvec4 v_info;
layout(location = 1) noperspective out vec3 v_colour;
layout(location = 2) noperspective out vec2 v_uv;
layout(location = 3) flat out uint v_texels;
layout(location = 4) flat out uvec4 v_op;
layout(location = 5) flat out uvec4 v_window;
layout(location = 6) flat out ivec4 v_sprite;
layout(location = 7) noperspective out float v_w;
layout(location = 8) noperspective out float v_trueDepth;
layout(location = 9) flat out uvec4 v_colourRG; // record.vert's, unused: a blade's colour is its corners'
layout(location = 10) flat out uvec4 v_colourB;

// Blade heights and root widths, in the lawn's units.
const vec2 kHeight = vec2(5.0, 14.0);
const vec2 kWidth = vec2(0.9, 1.8);
// The shades up a blade, and how much its turn to the light moves them.
const float kRootShade = 0.62;
const float kTipShade = 1.28;
const float kTurnShade = 0.22;
const vec3 kLight = vec3(0.48, 0.80, 0.36);
// A blade sinks over the last share of the distance it goes at; the ones left are up to this much wider; the whole
// lawn sinks over the last share of its reach.
const float kSink = 0.3;
const float kWidest = 4.0;
const float kLawnSink = 0.35;
// The least a blade's half width is drawn, target pixels: narrower, it would flicker between samples.
const float kLeastPixels = 0.6;

uint hash(uint v) { // PCG
    v = v * 747796405u + 2891336453u;
    v = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
    return (v >> 22u) ^ v;
}
vec2 halves(uint v) {
    return vec2(float(v & 0xFFFFu), float(v >> 16u)) / 65536.0;
}
vec3 colourOf(uint c) {
    return vec3(float(c & 0xFFu), float((c >> 8u) & 0xFFu), float((c >> 16u) & 0xFFu));
}

void main() {
    bool curved = gl_VertexIndex < kCoverStraight;
    uint at = uint(curved ? gl_VertexIndex : gl_VertexIndex - kCoverStraight);
    uint perBlade = curved ? uint(kCoverCurvedVertices) : 3u;
    uint blade = at / perBlade;
    uint vertex = at % perBlade;
    // The vertex's place: how far up its blade, and which side of it. A segment is (left, right, next left), (next
    // left, right, next right); the last only the first of the two, its next left the tip.
    const uint kStep[6] = uint[6](0u, 0u, 1u, 1u, 0u, 1u);
    const float kSide[6] = float[6](-1.0, 1.0, -1.0, -1.0, 1.0, 1.0);
    uint segments = curved ? uint(kCoverSegments) : 1u;
    uint corner = vertex % 6u;
    uint level = vertex / 6u + kStep[corner];
    float t = float(level) / float(segments);
    float side = level == segments ? 0.0 : kSide[corner];

    uint number = uint(gl_InstanceIndex);
    Tuft tuft = tufts[number];
    float unit = view.eye.w;
    uint h0 = hash(number * uint(kCoverBlades) + blade);
    uint h1 = hash(h0);
    uint h2 = hash(h1);
    uint h3 = hash(h2);
    vec2 stand = halves(h0);
    vec2 size = halves(h1);
    vec2 turn = halves(h2);
    vec2 look = halves(h3);

    // Its going: rank among its tuft's blades, moved on by the tuft's own share of a step.
    float rank = (float(blade) + halves(hash(number ^ 0x5BD1E995u)).x) / float(kCoverBlades);
    float distance_ = distance(tuft.root.xyz, view.eye.xyz);
    float whole = view.reach.x;
    float goes = whole * pow(max(rank, 1.0e-4), -2.0 / 3.0); // coverShare's inverse
    float grown = clamp((goes - distance_) / (kSink * goes), 0.0, 1.0);
    grown *= 1.0 - smoothstep(view.reach.z * (1.0 - kLawnSink), view.reach.z, distance_);
    float farther = max(distance_ / whole, 1.0);
    float wider = min(sqrt(farther * sqrt(farther)), kWidest);

    float angle = 6.2831853 * stand.y;
    vec2 off = tuft.root.w * sqrt(stand.x) * vec2(cos(angle), sin(angle));
    vec3 root = tuft.root.xyz + vec3(off.x, dot(off, unpackSnorm2x16(tuft.slope)), off.y);
    float tuftZ = dot(view.rows[2], vec4(tuft.root.xyz, 1.0));
    root.y += tuft.farLift * smoothstep(0.92 * view.ground.z, view.ground.z, tuftZ);
    // Most blades are short, a few tall; the tall ones arch.
    float tall = mix(size.x, size.x * size.x, 0.6);
    float share = float(tuft.far >> 24u) / 255.0;
    float height = unit * mix(kHeight.x, kHeight.y, tall) * share * grown;
    // None stands before the eye.
    height *= smoothstep(4.0 * unit, 15.0 * unit, distance(root, view.eye.xyz));

    float toward = 6.2831853 * turn.x;
    vec2 lean = vec2(cos(toward), sin(toward));
    float arch = clamp(0.25 + 0.75 * tall + 0.7 * (turn.y - 0.5), 0.0, 1.0);
    // The blade's curve: a quadratic from its root through a knee over it to its tip.
    vec3 knee = vec3(0.10 * lean.x, 0.74, 0.10 * lean.y);
    float out_ = mix(0.16, 0.80, arch);
    vec3 tip = vec3(out_ * lean.x, mix(0.99, 0.60, arch), out_ * lean.y);
    // The wind: gusts crossing the lawn, and a flutter of the blade's own.
    float phase = view.motion.x;
    float across = (root.x * 0.8 + root.z * 0.6) / (90.0 * unit);
    float gust = 0.55 + 0.45 * sin(phase * 0.55 - across * 2.3 + sin(root.z / (55.0 * unit)));
    vec2 blown = vec2(0.8, 0.6) * (gust + 0.35 * sin(phase * 2.1 + 6.2831853 * look.x)) * view.motion.y;
    tip.xz += blown;
    tip.y -= 0.35 * dot(blown, blown) + 0.12 * length(blown);
    knee.xz += 0.35 * blown;
    // The strongest foot near it parts it: it leans away and lies lower.
    float press = 0.0;
    vec2 away = vec2(0.0);
    for (int f = 0; f < kCoverFeet; f++) {
        vec3 from = root - view.feet[f].xyz;
        float flat_ = length(from.xz);
        float near = view.feet[f].w * (1.0 - smoothstep(0.35 * view.motion.z, view.motion.z, flat_)) *
                     clamp(1.5 - abs(from.y) / view.motion.z, 0.0, 1.0);
        if (near > press) {
            press = near;
            away = from.xz / max(flat_, 1.0e-3);
        }
    }
    tip.xz += 0.8 * press * away;
    tip.y *= 1.0 - 0.55 * press;
    knee.xz += 0.35 * press * away;
    knee.y *= 1.0 - 0.4 * press;

    // Straight blades are the curve's chord, which the curved ones come down to where the straight ones begin.
    float bent = 1.0 - smoothstep(0.55 * view.reach.y, view.reach.y, distance_);
    knee = mix(0.5 * tip, knee, bent);
    vec3 along = 2.0 * t * (1.0 - t) * knee + t * t * tip;
    vec3 tangent = normalize(mix(knee, tip - knee, t) + vec3(0.0, 1.0e-3, 0.0));
    vec3 spine = root + height * along;

    // It lies across its lean, turned a little either way.
    float skew = 1.1 * (look.y - 0.5);
    vec2 flat2 = vec2(-lean.y, lean.x) * cos(skew) + lean * sin(skew);
    vec3 breadth = vec3(flat2.x, 0.0, flat2.y);
    float halfWidth = 0.5 * unit * mix(kWidth.x, kWidth.y, size.y) * wider * mix(0.55, 1.0, share);
    halfWidth *= curved ? (level == 0u ? 0.85 : level == 1u ? 1.0 : 0.72) : 1.0;
    vec4 centre = vec4(spine, 1.0);
    float z = dot(view.rows[2], centre);
    float rootZ = dot(view.rows[2], vec4(root, 1.0));
    float pixel = max(z, 1.0) / (view.view.x * view.map.x);
    halfWidth = max(halfWidth, kLeastPixels * pixel);
    // Sunk, it is a point.
    halfWidth *= smoothstep(0.0, 0.15, grown);
    vec4 world = vec4(spine + side * halfWidth * breadth, 1.0);
    vec3 p = vec3(dot(view.rows[0], world), dot(view.rows[1], world), dot(view.rows[2], world));
    // One depth decides the whole blade, or its corners would part.
    bool drawn = height > 0.0 && rootZ - kHeight.y * unit >= view.view.w;

    v_info = uvec4(view.draw.x, 0u, view.draw.y, kShapeTriangle);
    uint op = v_info.x * kRecordOpWords;
    v_op = uvec4(ops[op + kOpFlags], ops[op + kOpColour], ops[op + kOpClut], 0u);
    v_window = uvec4(ops[op + kOpWindowXAnd], ops[op + kOpWindowXAdd], ops[op + kOpWindowYAnd], ops[op + kOpWindowYAdd]);
    v_sprite = ivec4(0);
    v_colourRG = uvec4(0u);
    v_colourB = uvec4(0u);
    v_uv = vec2(0.0);
    v_texels = 0u;
    if (!drawn) {
        gl_Position = vec4(-2.0, -2.0, 0.0, 1.0);
        v_colour = vec3(0.0);
        v_w = 1.0;
        v_trueDepth = 0.0;
        return;
    }

    vec3 facing = normalize(cross(breadth, tangent));
    facing = facing.y < 0.0 ? -facing : facing;
    float lit = kTurnShade * (dot(facing, normalize(kLight)) - 0.5);
    float shade = mix(kRootShade, kTipShade, t) + lit * t + 0.16 * (look.x - 0.5);
    // Far off a blade is its ground's colour.
    float fade = clamp((z - view.ground.x) / max(view.ground.y - view.ground.x, 1.0), 0.0, 1.0);
    vec3 ground = mix(colourOf(tuft.near), colourOf(tuft.far), fade);
    // Far off its own shading is finer than a pixel: what is left is how it differs from its neighbours.
    float off_ = smoothstep(whole, 5.0 * whole, distance_);
    shade = mix(shade, 1.0 + 0.30 * (look.x - 0.5) + 0.12 * (t - 0.5), off_);
    // Some blades are yellower.
    vec3 tint = mix(vec3(1.0, 1.0, 0.93), vec3(1.16, 1.04, 0.74), 0.55 * look.y * t);
    v_colour = min(ground * tint * shade, vec3(255.0));

    vec2 screen = view.view.x * p.xy / p.z + view.view.yz;
    vec2 place = screen * view.map.x + view.map.yz;
    float back = rootZ >= view.ground.z ? view.ground.w : 0.0;
    // Offscreen targets are Y-up; depth is 1/z (record.vert).
    gl_Position = vec4(place.x / target.size.x * 2.0 - 1.0,
                       -(place.y / target.size.y * 2.0 - 1.0),
                       1.0 / (p.z + back),
                       1.0);
    v_w = 1.0 / p.z;
    v_colour *= v_w;
    v_trueDepth = 1.0 / p.z;
}
