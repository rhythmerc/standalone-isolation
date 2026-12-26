#version 450
// Beams of light in dusty air (CA_FOGPLANE): sheets that fade as one comes near them, or far from them, or looks along them. src/render/haze.cpp.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
#extension GL_GOOGLE_include_directive : require
#include "haze.glsl"
struct Beam {
    vec4 row0, row1, row2;
    vec4 light;  // its colour; how opaque
    vec4 fades;  // of the distance: times it, and this; how much of it is seen from any side, and the rest from straight ahead
    vec4 dust;   // its dust: how often it goes over it, how far it has gone; how thick; one over how softly it meets what stands in it
};
layout(location = 0) in vec3 a_at;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in vec4 a_color;
layout(set = 0, binding = 0) uniform mediump sampler3D t_grade;
layout(set = 1, binding = 0) uniform Beams { Beam beams[MOST]; };
VIEWS;
#define TONE highp // (what adds up to much, or is next to nothing, is wrong in half: whole patches black, others of one pure color)
#include "tone.glsl"
#include "as_light.glsl"
layout(location = 0) out vec4 v_uv; // its own picture's; its dust's
layout(location = 1) out vec4 v_light;
layout(location = 2) flat out vec2 v_more; // how opaque; one over how softly
layout(location = 3) flat out int v_view;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const Beam b = beams[gl_InstanceIndex];
    const vec3 at = a_at * mat3(b.row0.xyz, b.row1.xyz, b.row2.xyz) + vec3(b.row0.w, b.row1.w, b.row2.w);
    gl_Position = view_proj[view] * vec4(at, 1.0);
    const vec3 n = normalize(a_normal * mat3(b.row0.xyz, b.row1.xyz, b.row2.xyz));
    const float near = clamp(gl_Position.w * b.fades.x + b.fades.y, 0.0, 1.0), ahead = dot(n, normalize(eyes[view].xyz - at));
    const float facing = ahead > 0.0 ? clamp(ahead * b.fades.w + b.fades.z, 0.0, 1.0) : 0.0; // (what is seen from both sides has a sheet for each)
    v_uv = vec4(a_uv, a_uv * b.dust.x + vec2(b.dust.y, 0.0));
    v_light = vec4(as_light(b.light.rgb * a_color.rgb * eyes[0].w), a_color.a * near * facing * b.dust.z);
    v_more = vec2(b.light.a, b.dust.w), v_view = view;
}
