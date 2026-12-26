#version 450
// What is on the glass of a helmet that is worn: dirt round its edge where no glove has wiped it, a little all over, and drops, each a small
// lens that has what is behind it the other way up. OVER: onto a finished picture, so what hides it is asked here; else into the particles' small one.
#extension GL_GOOGLE_include_directive : require
precision highp float;
#include "visor.glsl"
layout(location = 0) in vec3 v_light;
layout(location = 1) in vec3 v_uv;
layout(location = 2) in float v_depth;
layout(location = 3) flat in int v_view;
layout(location = 0) out vec4 o_color;
layout(set = 2, binding = 0) uniform mediump sampler2D t_dirt;
layout(set = 2, binding = 1) uniform mediump sampler2D t_small;
layout(set = 2, binding = 2) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
layout(set = 2, binding = 3) uniform mediump sampler2D t_drops;    // which way they face
layout(set = 2, binding = 4) uniform mediump sampler2D t_drop;     // where they are
layout(set = 2, binding = 5) uniform mediump sampler3D t_grade;    // (level.frag's)
#define TONE highp // (what adds up to much, or is next to nothing, is wrong in half: whole patches black, others of one pure color)
#include "tone.glsl"
#ifndef OVER
#include "as_light.glsl"
#include "curve.glsl"
#endif
VISOR(set = 3);
layout(set = 3, binding = 1) uniform Frame { vec4 drawn, one; }; // where in it the frame was drawn: top left, size; one over the picture's size

void main() {
    const highp vec2 at = gl_FragCoord.xy * one.xy * drawn.zw;
    const bool black = look.w < 0.0; // (what closes the helmet below)
#ifdef OVER
    if (v_depth * gl_FragCoord.w < textureLod(u_color, vec3(drawn.xy + at, float(v_view)), 0.0).a) discard;
#endif
    if (black) { o_color = vec4(0.0, 0.0, 0.0, 1.0); return; }
    const float edge = texture(t_dirt, v_uv.xy).r, bits = texture(t_small, v_uv.xy * look.w).r, drop = texture(t_drop, v_uv.xy * around.z).r * clamp(v_uv.z * 2.0, 0.0, 1.0);
    const float much = clamp(edge * (0.35 + 0.5 * bits) + 0.12 * v_uv.z * bits * bits, 0.0, 1.0);
#ifdef OVER
    const vec3 color = toned(v_light * (0.25 + 0.75 * bits) * look.x);
#else // (kept as light)
    const vec3 color = as_light(v_light * (0.25 + 0.75 * bits) * look.x);
#endif
    vec4 seen = vec4(color * much, much);
    if (drop > 0.02) {
        const vec2 way = texture(t_drops, v_uv.xy * around.z).rg * 2.0 - 1.0;
        vec3 through = textureLod(u_color, vec3(drawn.xy + clamp(at + way * vec2(-0.12, 0.12), vec2(0.0), drawn.zw), float(v_view)), 0.0).rgb;
#ifndef OVER
        const float y = max(dot(through, BRIGHT), 1e-3);
        through *= light_behind(through, y) / y;
#else
        through = min(through, vec3(1.0));
#endif
        seen = mix(seen, vec4(through, 1.0), drop * 0.75 * clamp(dot(way, way) * 2.0, 0.15, 1.0));
    }
    if (max(seen.a, max(seen.r, max(seen.g, seen.b))) < 0.004) discard;
    if (look.y < 0.5) seen.rgb = pow(clamp(seen.rgb, 0.0, 1.0), vec3(1.0 / 2.2));
    o_color = seen;
}
