#version 450
// The game's particles that add their light to what is behind them: drops, splashes, rings on a wet floor. OVER: onto the
// picture the smoothing over time has made (which would make a haze of them), so what hides them is asked here.
// ROUND: smoke as soft balls instead of cards. How much of one the sight goes through is worked out, and its wisps are noise that stands still in the world:
// so nothing turns with the head, each eye sees it from its own side, things go into it without an edge, and so does the head.
#extension GL_GOOGLE_include_directive : require
precision highp float;
#include "particles.glsl"
layout(location = 0) in vec4 v_color;
layout(location = 1) in vec4 v_uv;
layout(location = 2) in vec2 v_mix;
layout(location = 0) out vec4 o_color;
#ifdef FIRST // smoke, onto the frame before that is smoothed over time (SmoothingOptions::smoke_first): into the second picture; of the first it hides what is there, a flame behind it
layout(location = 1) out vec4 o_first;
#endif
layout(set = 2, binding = 0) uniform mediump sampler2D t_picture;
#ifdef ROUND
layout(set = 2, binding = 1) uniform mediump sampler3D t_wisps;
layout(location = 5) in vec3 v_ray;
layout(location = 6) flat in vec4 v_ball;
layout(location = 7) flat in vec3 v_wisps;
#else
layout(set = 2, binding = 1) uniform mediump sampler2D t_flow; // which way the picture goes
#endif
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
layout(set = 3, binding = 1) uniform Frame { vec4 drawn, one; }; // where in it the frame was drawn: top left, size; one over the picture's size; z: 1: it is a picture of the depths alone, in red
                                                                 // w: 1: SMALL looks there before all else (as it was), not only where its own picture shows something
#define DEPTH_IN(t) (one.z > 0.5 ? (t).r : (t).a)
#ifdef READS // SMALL, and the same depth is what this pass has here (depth_input.h): no look into memory
layout(input_attachment_index = 0, set = 4, binding = 0) uniform highp subpassInput u_behind;
#define BEHIND subpassLoad(u_behind).r
#else
#define BEHIND DEPTH_IN(textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(v_view)), 0.0))
#endif
#endif

void main() {
#ifdef ROUND
    const float size = length(v_ray), along = dot(v_ball.xyz, v_ray) / size, beside = dot(v_ball.xyz, v_ball.xyz) - along * along, radius = v_ball.w;
    const float half_way = radius * radius - beside;
    if (half_way <= 0.0) discard;
    const float behind = BEHIND;
    const float solid = size * gl_FragCoord.w / (behind * 19.9995 + 0.0005), s = sqrt(half_way), into = max(along - s, 0.0), out_of = min(along + s, solid); // m along this ray
    if (out_of <= into) discard;
    const float through = (out_of - into) / (2.0 * radius), core = half_way / (radius * radius);
    const vec3 seen_at = (v_ray * (0.5 * (into + out_of) / size) - v_ball.xyz) / radius;
    const float wisp = textureLod(t_wisps, seen_at * 0.3 + v_wisps, 0.0).r;
    const float solid_ = smoothstep(0.0, 1.0, core * 2.1 - (1.0 - wisp) * 1.7) * min(through * through * 1.7, 1.0) * min((into + out_of) * 1.1, 1.0); // (little of it where it only brushes something, and within half a metre of the eye)
    // (Its color and how much it hides: the picture's, about the middle of what a card would show now. Not from its smallest sizes: those can be empty.)
    const float fine = log2(max(float(textureSize(t_picture, 0).y) / max(frames.x > 0.5 ? frames.y : 1.0, 1.0), 4.0)) - 2.0;
    const vec4 usual = mix(textureLod(t_picture, v_uv.xy, fine), textureLod(t_picture, v_uv.zw, fine), v_mix.x);
    const vec4 texel = vec4(usual.rgb, min(solid_ * usual.a * 1.5, 1.0));
    const float soft = 1.0;
#else
#if defined(OVER) || defined(SMALL)
    float gap = 1e6; // to what is behind it, m
#ifdef SMALL
    // Only what fades near what is behind it looks for that; and, but for one.w, only once its own picture has something to show there. Layer over layer of smoke looked
    // into the frame for each of its pixels, empty corners too, and that look is what the smoke's pass takes most of its time for.
#ifdef READS
    const bool fades = true, first = true;
#else
    const bool fades = more.y > 0.0 || more.w > 0.0, first = one.w > 0.5;
#endif
    if (fades && first) {
#endif
    const highp float behind = BEHIND;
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
    const float own = texel.a; // (as its picture has it, before a ramp)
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
#endif
    float strong_ = texel.a;
#ifndef ROUND // (a ball grows thin all over)
    if (look.w > 0.5) strong_ = (strong_ - (1.0 - v_color.a)) / max(v_color.a, 1e-3);
#endif
    float much = clamp(strong_ * v_color.a * look.z, 0.0, 1.0);
    if (kind.x > 0.0) much = step(kind.x, much);
#if !defined(ROUND) && (defined(OVER) || defined(SMALL))
#ifdef SMALL
    if (fades && !first) {
        if (much < 0.004) discard; // (nothing here, however it fades)
        gap = 1.0 / (BEHIND * 19.9995 + 0.0005) - 1.0 / gl_FragCoord.w;
        if (more.y > 0.0 && gap <= 0.0) discard;
    }
#endif
    if (more.y > 0.0 || more.w > 0.0) {
        const float past = max(abs(gap) - 0.1 * (1.0 - own), 0.0);
        soft = (more.y > 0.0 ? min(past / more.y, 1.0) : 1.0) * (more.w > 0.0 ? 1.0 - min(past / more.w, 1.0) : 1.0);
        soft *= soft * (3.0 - 2.0 * soft);
    }
#endif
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
#ifdef FIRST
    o_first = o_color, o_color.rgb = vec3(0.0);
#endif
}
