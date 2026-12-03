#version 450
// The nearest caster's depth along the light's view axis (shadow.vert).
layout(location = 0) in float v_depth;
layout(location = 0) out vec4 o_depth;
void main() { o_depth = vec4(v_depth, 0.0, 0.0, 0.0); }
