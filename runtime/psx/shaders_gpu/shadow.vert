#version 450
// The shadow map's casters (RecordShadowMap): three corners a triangle from `first`, each taken to its view position
// from the light by `rows`; the map looks along the view axis and spans `area` (origin, size) of the view's x and y.
layout(std430, set = 0, binding = 0) readonly buffer Casters { vec4 corners[]; };
layout(set = 1, binding = 0) uniform Placement {
    vec4 area;
    vec4 rows[3];
    uvec4 first; // the first corner, the cascade's half of the map
    vec4 behind; // how far behind the light's camera a caster still counts
} u;
layout(location = 0) out float v_depth;
void main() {
    vec4 corner = vec4(corners[u.first.x + uint(gl_VertexIndex)].xyz, 1.0);
    vec3 c = vec3(dot(u.rows[0], corner), dot(u.rows[1], corner), dot(u.rows[2], corner));
    vec2 at = (c.xy - u.area.xy) / u.area.zw;
    at.y = (at.y + float(u.first.y)) * 0.5;
    v_depth = c.z;
    // Offscreen targets are Y-up: row 0 is NDC +1. The depth test keeps the nearest: larger nearer.
    gl_Position = vec4(at.x * 2.0 - 1.0, -(at.y * 2.0 - 1.0), 1.0 / (1.0 + u.behind.x + c.z), 1.0);
}
