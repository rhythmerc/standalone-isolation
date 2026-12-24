#version 450
// What a lamp's light falls on first, into its map (render/shadow_maps.h). SKINNED: a character's part.
layout(location = 0) in vec3 a_pos;
layout(location = 3) in vec2 a_uv;
layout(location = 5) in vec4 a_row0; // level.vert's
layout(location = 6) in vec4 a_row1;
layout(location = 7) in vec4 a_row2;
layout(location = 9) in vec4 a_diffuse_scale;
layout(location = 10) in vec4 a_atlas;
#ifdef SKINNED
layout(location = 11) in uvec4 a_bones;
layout(location = 12) in vec4 a_weights;
layout(std430, set = 0, binding = 0) readonly buffer Bones { vec4 bones[]; };
#endif
layout(set = 1, binding = 0) uniform Map { mat4 to_map; };
layout(location = 0) out vec3 v_uv; // and how opaque it is

void main() {
#ifdef SKINNED
    const uvec4 at = (uvec4(uint(a_row0.x)) + a_bones) * 3u;
    const vec4 row0 = bones[at.x] * a_weights.x + bones[at.y] * a_weights.y + bones[at.z] * a_weights.z + bones[at.w] * a_weights.w;
    const vec4 row1 = bones[at.x + 1u] * a_weights.x + bones[at.y + 1u] * a_weights.y + bones[at.z + 1u] * a_weights.z + bones[at.w + 1u] * a_weights.w;
    const vec4 row2 = bones[at.x + 2u] * a_weights.x + bones[at.y + 2u] * a_weights.y + bones[at.z + 2u] * a_weights.z + bones[at.w + 2u] * a_weights.w;
#else
    const vec4 row0 = a_row0, row1 = a_row1, row2 = a_row2;
#endif
    const vec4 p = vec4(a_pos, 1.0);
    v_uv = vec3(a_uv * a_atlas.zw + a_atlas.xy, a_diffuse_scale.a);
    gl_Position = to_map * vec4(dot(row0, p), dot(row1, p), dot(row2, p), 1.0);
}
