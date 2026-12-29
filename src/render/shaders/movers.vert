#version 450
// What moved since the last frame, drawn once more where it is, with where it was (Temporal::movers). MULTIVIEW: both eyes
// in one pass. SKINNED: a character's part, its bones now and then.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec4 a_now0; // the placement's rows (SKINNED: in the first, its first bone)
layout(location = 2) in vec4 a_now1;
layout(location = 3) in vec4 a_now2;
layout(location = 4) in vec4 a_was0; // and in the last frame drawn
layout(location = 5) in vec4 a_was1;
layout(location = 6) in vec4 a_was2;
layout(location = 9) in float a_through; // 1: seen through; below 0: a screen, whose picture changes; and 4 more: what it glows by our doing changes, too
#ifdef SKINNED
layout(location = 7) in uvec4 a_bones;
layout(location = 8) in vec4 a_weights;
layout(std430, set = 0, binding = 0) readonly buffer Bones { vec4 bones[]; };
vec3 bent(uint first) {
    const uvec4 at = (uvec4(first) + a_bones) * 3u;
    const vec4 p = vec4(a_pos, 1.0);
    vec3 sum = vec3(0.0);
    for (int k = 0; k < 4; ++k) sum += a_weights[k] * vec3(dot(bones[at[k]], p), dot(bones[at[k] + 1u], p), dot(bones[at[k] + 2u], p));
    return sum;
}
#endif
layout(set = 1, binding = 0) uniform Views { mat4 now[2]; mat4 was[2]; };
layout(location = 0) out vec4 v_now;
layout(location = 1) out vec4 v_was;
layout(location = 2) flat out float v_through;
layout(location = 3) flat out int v_view;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
#ifdef SKINNED
    const vec3 here = bent(uint(a_now0.x)), there = bent(uint(a_was0.x));
#else
    const vec4 p = vec4(a_pos, 1.0);
    const vec3 here = vec3(dot(a_now0, p), dot(a_now1, p), dot(a_now2, p)), there = vec3(dot(a_was0, p), dot(a_was1, p), dot(a_was2, p));
#endif
    v_now = now[view] * vec4(here, 1.0);
    v_was = was[view] * vec4(there, 1.0);
    v_through = a_through, v_view = view;
    gl_Position = v_now;
    if (a_through > 0.5 && a_through != 4.0) gl_Position.z = 1e-6 * v_now.w; // (behind all that is solid and moves, whose motion is surer)
}
