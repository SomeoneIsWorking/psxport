#version 450
// The shadow map's casters (RecordShadowMap): three vertices a triangle, each its view position from the light; the
// map looks along the view axis and spans `area` (origin, size) of the view's x and y.
layout(std430, set = 0, binding = 0) readonly buffer Casters { vec4 corners[]; };
layout(set = 1, binding = 0) uniform Area { vec4 area; } map;
layout(location = 0) out float v_depth;
void main() {
    vec4 c = corners[gl_VertexIndex];
    vec2 at = (c.xy - map.area.xy) / map.area.zw;
    v_depth = c.z;
    // Offscreen targets are Y-up: row 0 is NDC +1. The depth test keeps the nearest: larger nearer.
    gl_Position = vec4(at.x * 2.0 - 1.0, -(at.y * 2.0 - 1.0), 1.0 / (1.0 + c.z), 1.0);
}
