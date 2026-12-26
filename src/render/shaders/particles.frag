#version 450
// The game's particles that add their light to what is behind them: drops, splashes, rings on a wet floor. OVER: onto the
// picture the smoothing over time has made (which would make a haze of them), so what hides them is asked here.
#extension GL_GOOGLE_include_directive : require
precision highp float;
#include "particles.glsl"
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec4 v_uv;
layout(location = 2) in vec2 v_mix;
layout(location = 0) out vec4 o_color;
layout(set = 2, binding = 0) uniform mediump sampler2D t_picture;
layout(set = 2, binding = 1) uniform mediump sampler2D t_flow; // which way the picture goes
PARTICLES(set = 3);
#if defined(OVER) || defined(SMALL)
layout(set = 2, binding = 3) uniform mediump sampler3D t_grade; // (level.frag's)
layout(set = 2, binding = 4) uniform mediump sampler2D t_ramp; // colors, by how strong the picture is
#else
layout(set = 2, binding = 2) uniform mediump sampler3D t_grade;
layout(set = 2, binding = 3) uniform mediump sampler2D t_ramp;
#endif
#define TONE highp // (what adds up to much, or is next to nothing, is wrong in half: whole patches black, others of one pure color)
#include "tone.glsl"
#include "as_light.glsl"
#if defined(OVER) || defined(SMALL) // SMALL: into a picture of their own, whose depths are the frame's
layout(location = 3) in float v_depth; // clip space's: times 1 / w it is the depth
layout(location = 4) flat in int v_view;
layout(set = 2, binding = 2) uniform highp sampler2DArray u_color; // the frame; alpha: its depth
layout(set = 3, binding = 1) uniform Frame { vec4 drawn, one; }; // where in it the frame was drawn: top left, size; one over the picture's size
#endif

void main() {
#if defined(OVER) || defined(SMALL)
    float gap = 1e6; // to what is behind it, m
#ifdef SMALL
    if (more.y > 0.0 || more.w > 0.0) {
#endif
    const highp float behind = textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_view)), 0.0).a;
#ifdef OVER
    if (v_depth * gl_FragCoord.w < behind) discard;
#endif
    gap = 1.0 / (behind * 19.9995 + 0.0005) - 1.0 / gl_FragCoord.w; // (from 0.05 m to 2000)
#ifdef SMALL
    }
#endif
    if (more.y > 0.0 && gap <= 0.0) discard;
#endif
    vec4 texel;
    if (flow.x > 0.0) {
        const vec2 way = (texture(t_flow, v_uv.xy).rg * 2.0 - 1.0) * flow.w, at = v_uv.xy * flow.z;
        const vec2 part = fract((time.w * flow.y + vec2(0.0, 0.5 * flow.x)) / flow.x);
        texel = mix(texture(t_picture, at - way * part.x), texture(t_picture, at - way * part.y), abs(1.0 - 2.0 * part.x));
    } else texel = mix(texture(t_picture, v_uv.xy), texture(t_picture, v_uv.zw), v_mix.x);
    float soft = 1.0;
#if defined(OVER) || defined(SMALL)
    if (more.y > 0.0 || more.w > 0.0) {
        const float past = max(abs(gap) - 0.1 * (1.0 - texel.a), 0.0);
        soft = (more.y > 0.0 ? min(past / more.y, 1.0) : 1.0) * (more.w > 0.0 ? 1.0 - min(past / more.w, 1.0) : 1.0);
        soft *= soft * (3.0 - 2.0 * soft);
    }
#endif
    if (ramp.x + ramp.y > 0.0) {
        float strong = ramp.x > 0.5 ? texel.g : texel.a;
        if (ramp.y > 0.0) {
            const float through = min(v_mix.y / ramp.y, 1.0);
            const vec2 in_ = smoothstep(0.0, 1.0, (strong - mix(bounds.xz, bounds.yw, through)) * ramp.z);
            strong = clamp(in_.x - in_.y, 0.0, 1.0);
        }
        if (ramp.x > 0.5) {
            const vec4 hue = textureLod(t_ramp, vec2(strong, ramp.w > 0.0 ? 1.0 - v_uv.y * ramp.w : 0.5), 0.0);
            texel = vec4(hue.rgb, ramp.x > 1.5 ? hue.a : texel.a);
        } else texel.a = strong;
    }
    if (look.w > 0.5) texel.a = (texel.a - (1.0 - v_color.a)) / max(v_color.a, 1e-3);
    float much = clamp(texel.a * v_color.a * look.z, 0.0, 1.0);
    if (kind.x > 0.0) much = step(kind.x, much);
    much *= soft;
    if (much < 0.004) discard;
    much = (much - 0.004) * (1.0 / 0.996); // (from nothing on: strongly lit, even so little was seen to end at a line)
#ifdef SMALL
    vec3 color = as_light(texel.rgb * texel.rgb * v_color.rgb * (look.x * mix(much, 1.0, tint.w))); // (what hides is seen as any surface is; what only adds, less of its light)
#else
    vec3 color = toned(texel.rgb * texel.rgb * v_color.rgb * (look.x * mix(much, 1.0, tint.w)));
#endif
    if (look.y < 0.5) color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    o_color = vec4(color * (kind.y > 0.5 ? soft : mix(1.0, much, tint.w)), much * tint.w);
}
