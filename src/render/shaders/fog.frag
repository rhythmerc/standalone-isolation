#version 450
// A ball of fog, as the game has it: how much of it the sight goes through, as dense as where that comes nearest its middle.
#extension GL_GOOGLE_include_directive : require
precision highp float;
#include "haze.glsl"
layout(location = 0) in vec3 v_ray;
layout(location = 1) flat in vec4 v_from;
layout(location = 2) flat in mediump vec4 v_light;
layout(location = 3) flat in vec4 v_thick;
layout(location = 4) flat in vec4 v_fades;
layout(location = 5) flat in int v_view;
layout(location = 0) out mediump vec4 o_color; // light, not toned; how much it hides
layout(set = 2, binding = 0) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
FRAME;

void main() {
    const float len = length(v_ray), along = dot(v_from.xyz, v_ray) / len, size = v_from.w;
    const float half_way = along * along - dot(v_from.xyz, v_from.xyz) + size * size;
    if (half_way <= 0.0) discard;
    const float s = sqrt(half_way), solid = BEHIND(v_view) * len * gl_FragCoord.w; // (along this ray)
    const float into = max(-along - s, 0.0);
    if (into >= solid) discard;
    const float out_of = max(-along + s, 0.0), end = v_thick.w > 0.5 ? min(out_of, solid) : out_of;
    float thin = 1.0 + min(length(v_from.xyz + v_ray / len * clamp(-along, into, end)) / size, 1.0);
    thin *= thin, thin *= thin, thin *= thin, thin *= thin; // (to the 16th)
    mediump float much = (1.0 - exp((into - end) * v_thick.x / thin)) * v_light.a;
    much *= clamp(into * v_fades.x + v_fades.y, 0.0, 1.0) * clamp(into * v_fades.z + v_fades.w, 0.0, 1.0);
    if (v_thick.y > 0.0) much *= 0.5 - 0.5 * cos(3.14159274 * min((solid - into) * v_thick.y, 1.0));
    o_color = vec4(v_light.rgb * much, much);
}
