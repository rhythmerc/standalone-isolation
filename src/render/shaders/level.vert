#version 450
// A level's surfaces, instanced. MULTIVIEW: both eyes in one pass.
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

layout(set = 1, binding = 0) uniform Views { mat4 view_proj[2]; };

layout(location = 0) out vec3 v_pos;
layout(location = 1) out vec3 v_normal;
layout(location = 2) out vec4 v_tangent;
layout(location = 3) out vec2 v_uv;
layout(location = 4) out vec4 v_color;
layout(location = 5) out vec4 v_scale;

vec3 turn(vec3 d) { return vec3(dot(a_row0.xyz, d), dot(a_row1.xyz, d), dot(a_row2.xyz, d)); }

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const vec4 p = vec4(a_pos, 1.0);
    v_pos = vec3(dot(a_row0, p), dot(a_row1, p), dot(a_row2, p));
    v_normal = turn(a_normal.xyz);
    v_tangent = vec4(turn(a_tangent.xyz), a_tangent.w);
    v_uv = a_uv * a_atlas.zw + a_atlas.xy;
    v_color = a_color * a_vertex_scale;
    v_scale = a_diffuse_scale;
    gl_Position = view_proj[view] * vec4(v_pos, 1.0);
}
