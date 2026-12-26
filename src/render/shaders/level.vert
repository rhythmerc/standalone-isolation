#version 450
// A level's surfaces, instanced. MULTIVIEW: both eyes in one pass. SKINNED: a character's, bent by its bones.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec4 a_normal;
layout(location = 2) in vec4 a_tangent; // w: the bitangent's side
layout(location = 3) in vec2 a_uv;
layout(location = 4) in vec4 a_color;
layout(location = 5) in vec4 a_row0; // the placement: the world's x, y and z rows
layout(location = 6) in vec4 a_row1;
layout(location = 7) in vec4 a_row2;
layout(location = 8) in vec4 a_vertex_scale; // and its own scales of the vertex color and the diffuse one
layout(location = 9) in vec4 a_diffuse_scale;
layout(location = 10) in vec4 a_atlas; // and its part of the pictures: offset, scale

#ifdef SKINNED
layout(location = 11) in uvec4 a_bones;
layout(location = 12) in vec4 a_weights;
layout(std430, set = 0, binding = 0) readonly buffer Bones { vec4 bones[]; }; // three rows each, the mesh at rest to the world
#endif
layout(location = 13) in ivec2 a_room; // whose cube it reflects, -1: its material's own; how it glows, 0: as its material says
layout(location = 14) in vec2 a_lightmap;
layout(location = 15) in vec4 a_lightmap_place; // scale, offset; below 0: it is in no lightmap
layout(set = 1, binding = 0) uniform Views { mat4 view_proj[2]; };

layout(location = 0) out vec3 v_pos;
layout(location = 1) out vec3 v_normal;
layout(location = 2) out vec4 v_tangent;
layout(location = 3) out vec2 v_uv;
layout(location = 4) out vec4 v_color;
layout(location = 5) out vec4 v_scale;
layout(location = 6) out vec2 v_weight; // of dirt: how clean (the color's red and green), and how much a noise may change that
layout(location = 7) flat out ivec2 v_room; // (whole all the way: a half added for safety was rounded to the next cube)
layout(location = 8) out vec2 v_lightmap;

vec4 row0, row1, row2;
vec3 turn(vec3 d) { return vec3(dot(row0.xyz, d), dot(row1.xyz, d), dot(row2.xyz, d)); }

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
#ifdef SKINNED
    const uvec4 at = (uvec4(uint(a_row0.x)) + a_bones) * 3u; // (its first bone, in the place of its placement)
    row0 = bones[at.x] * a_weights.x + bones[at.y] * a_weights.y + bones[at.z] * a_weights.z + bones[at.w] * a_weights.w;
    row1 = bones[at.x + 1u] * a_weights.x + bones[at.y + 1u] * a_weights.y + bones[at.z + 1u] * a_weights.z + bones[at.w + 1u] * a_weights.w;
    row2 = bones[at.x + 2u] * a_weights.x + bones[at.y + 2u] * a_weights.y + bones[at.z + 2u] * a_weights.z + bones[at.w + 2u] * a_weights.w;
#else
    row0 = a_row0;
    row1 = a_row1;
    row2 = a_row2;
#endif
    const vec4 p = vec4(a_pos, 1.0);
    v_pos = vec3(dot(row0, p), dot(row1, p), dot(row2, p));
    v_normal = turn(a_normal.xyz);
    v_tangent = vec4(turn(a_tangent.xyz), a_tangent.w);
    v_uv = a_uv * a_atlas.zw + a_atlas.xy;
    v_color = a_color * a_vertex_scale;
    v_weight.x = clamp(v_color.r + v_color.g, 0.0, 1.0);
    v_weight.y = 1.0 - 2.0 * abs(v_weight.x - 0.5); // (here, not a pixel: from all to none it stays little, and the edge soft)
    v_scale = a_diffuse_scale;
    v_room = a_room;
    v_lightmap = a_lightmap * a_lightmap_place.xy + a_lightmap_place.zw;
    gl_Position = view_proj[view] * vec4(v_pos, 1.0);
}
