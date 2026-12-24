#version 450
// How far a point moved over the picture, and in depth, since the last frame; and its depth, by which it is known.
layout(location = 0) in vec4 v_now;
layout(location = 1) in vec4 v_was;
layout(location = 0) out vec4 o_moved;
void main() { o_moved = vec4(v_was.w > 1e-4 ? v_now.xyz / v_now.w - v_was.xyz / v_was.w : vec3(0.0), gl_FragCoord.z); }
