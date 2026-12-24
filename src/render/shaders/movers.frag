#version 450
// How far a point moved over the picture, and in depth, since the last frame; and its depth, by which it is known: below 0 if it is
// seen through, as the frame has the depth of what is behind.
layout(location = 0) in vec4 v_now;
layout(location = 1) in vec4 v_was;
layout(location = 2) flat in float v_through;
layout(location = 0) out vec4 o_moved;
void main() {
    const float depth = v_now.z / v_now.w;
    o_moved = vec4(v_was.w > 1e-4 ? v_now.xyz / v_now.w - v_was.xyz / v_was.w : vec3(0.0), v_through > 0.5 ? -depth : depth);
}
