#version 450
// Balls of fog (CA_FOGSPHERE): the side of each that is turned away, so that one may stand in it. src/render/haze.cpp.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
#extension GL_GOOGLE_include_directive : require
#include "haze.glsl"
struct Ball {
    vec4 place;  // its middle and its size
    vec4 light;  // its colour times how strong; how opaque
    vec4 thick;  // how dense; one over how softly it meets what stands in it (0: hard); how much of its size there is anything to see in; 1: what stands in it cuts it short
    vec4 fades;  // times the distance, and this: twice
};
layout(location = 0) in vec3 a_way;
layout(set = 0, binding = 0) uniform mediump sampler3D t_grade;
layout(set = 1, binding = 0) uniform Balls { Ball balls[MOST]; };
VIEWS;
#define TONE highp // (what adds up to much, or is next to nothing, is wrong in half: whole patches black, others of one pure color)
#include "tone.glsl"
#include "as_light.glsl"
layout(location = 0) out vec3 v_ray;                    // from the eye
layout(location = 1) flat out vec4 v_from;              // the eye from its middle; its size
layout(location = 2) flat out vec4 v_light;
layout(location = 3) flat out vec4 v_thick;
layout(location = 4) flat out vec4 v_fades;
layout(location = 5) flat out int v_view;

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const Ball b = balls[gl_InstanceIndex];
    const vec3 at = b.place.xyz + a_way * (b.place.w * b.thick.z);
    gl_Position = view_proj[view] * vec4(at, 1.0);
    v_ray = at - eyes[view].xyz, v_from = vec4(eyes[view].xyz - b.place.xyz, b.place.w), v_view = view;
    v_light = vec4(as_light(b.light.rgb * eyes[0].w), b.light.a), v_thick = b.thick, v_fades = b.fades;
}
