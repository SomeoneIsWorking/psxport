#version 450
// The shadow map's casters (RecordRasterizer, present::ShadowCaster): three vertices a triangle, each its place on
// the light's screen and its 1/z from the light; the map spans `area` (origin, size) of the light's screen.
layout(std430, set = 0, binding = 0) readonly buffer Casters { vec4 corners[]; };
layout(set = 1, binding = 0) uniform Area { vec4 area; } map;
void main() {
    vec4 c = corners[gl_VertexIndex];
    vec2 at = (c.xy - map.area.xy) / map.area.zw;
    // Offscreen targets are Y-up: row 0 is NDC +1.
    gl_Position = vec4(at.x * 2.0 - 1.0, -(at.y * 2.0 - 1.0), c.z, 1.0);
}
