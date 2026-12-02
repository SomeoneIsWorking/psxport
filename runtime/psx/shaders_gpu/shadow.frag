#version 450
// The nearest caster's 1/z from the light (shadow.vert), 0 where none stands.
layout(location = 0) out vec4 o_inverseZ;
void main() { o_inverseZ = vec4(gl_FragCoord.z, 0.0, 0.0, 0.0); }
