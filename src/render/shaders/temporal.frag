#version 450
#extension GL_GOOGLE_include_directive : require
// Temporal antialiasing (render/temporal.h), after open-ac's (MIT): the new frame blended into the last ones, each pixel's
// history from where its depth says it was. Worked in about the display's space (square roots). Colors in half precision,
// places and depths in full.
// UPSCALE: the history and what is shown are larger than the frame. Each of their pixels takes the frame's samples around it,
// where the jitter put them, and the new frame counts for less the farther its nearest sample is.
layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;

layout(set = 2, binding = 0) uniform highp sampler2DArray u_color;   // linear; alpha: the depth (reversed: 0 nothing drawn)
layout(set = 2, binding = 1) uniform highp sampler2DArray u_history; // square roots; alpha: its depth
layout(set = 2, binding = 2) uniform highp sampler2DArray u_movers;  // what moved by itself (movers.frag)
layout(set = 2, binding = 3) uniform highp sampler2DArray u_left;    // and in the last frame
#ifdef ADDED // particles, drawn small (particles.cpp): onto what is shown, not into the history. Here, as adding them over the whole picture in a draw of its own cost the Quest twice as much
layout(set = 2, binding = 4) uniform mediump sampler2DArray u_added;
#endif
#include "movers.glsl"

layout(set = 3, binding = 0) uniform Temporal {
    mat4 was_at[2]; // clip space this frame -> the last
    vec4 size;      // and one over it
    vec4 share;     // the new frame's: on the same surface, elsewhere; 1: there is a history; 1: the target encodes sRGB
    vec4 reach;     // standard deviations: on the same surface, elsewhere; and there this much more; 1: the sharp history
    vec4 motion;    // the new frame's share on the same surface as it moves; one over the pixels a frame that takes;
                    // unused; how much of the trust stays as it moves
    vec4 part;   // where in u_color the frame was drawn: its top left, its bottom right pixel
    vec4 before; // the part of u_history the last frame filled, and one over all of it
    vec4 near, far, corners; // the samples' weights: own, above, below, right; left; the corners
    vec4 up;                 // UPSCALE: the jitter, the frame's pixels; how fast a sample's weight falls; and the new frame's share
    vec4 movers;             // the size of u_movers and one over it; 0: nothing moved
    vec4 left;               // u_left's
    vec4 added;              // ADDED: the part of u_added that is used
};
#ifdef HISTORY_ALONE // (temporal_sharpen.frag then writes the target)
layout(location = 0) out highp vec4 o_history;
#else
layout(location = 0) out mediump vec4 o_color;
layout(location = 1) out highp vec4 o_history;
#endif

#ifdef ADDED
// The game's curve (render/grade.h) and the way back.
mediump float curve(mediump float x) { return x < 0.25 ? 0.232727 * x / (0.25 - 0.2 * x) : 0.709091 * (x - 0.25) / (0.95 * x + 0.25) + 0.290909; }
mediump float light_of(mediump float y) {
    const mediump float t = min((y - 0.290909) * 1.410256, 1.0);
    return y < 0.290909 ? y * 0.25 / (0.232727 + 0.2 * y) : (0.25 + 0.25 * t) / (1.0 - 0.95 * t);
}
// Smoke over the picture. Both are toned already, and smoke hides light, not what a display makes of it: a lamp ten times white is
// still white behind it. So their brightness is mixed as light, and toned again.
mediump vec3 through(mediump vec3 c, mediump vec4 s) {
    const mediump vec3 BRIGHT = vec3(0.299, 0.587, 0.114);
    const mediump float most = max(c.r, max(c.g, c.b)), y = max(dot(c, BRIGHT), 1e-3), y_s = max(dot(s.rgb, BRIGHT), 1e-3), share = max(s.a, y_s);
    const mediump float of_c = (most > 1.0 ? 4.0 * exp2(min((most - 1.0) * (1.0 / 0.06), 6.0)) : light_of(min(y, 0.947))) * (1.0 - s.a); // (BEYOND, tone.glsl)
    const mediump float of_s = light_of(y_s / share) * share;
    const mediump vec3 both = c * (of_c / y) + s.rgb * (of_s / y_s);
    return both * (curve(of_c + of_s) / max(dot(both, BRIGHT), 1e-3));
}
#endif
const mediump float OWN_MOVES = 0.8; // how much of the trust below goes as a thing moves by itself, two pixels a frame: its light changes, too

// Luma and two chromas: the colors around a pixel vary mostly in luma, so a box in these fits them closely.
mediump vec3 to_ycc(mediump vec3 c) { return vec3(dot(c, vec3(0.25, 0.5, 0.25)), 0.5 * (c.r - c.b), dot(c, vec3(-0.25, 0.5, -0.25))); }
mediump vec3 from_ycc(mediump vec3 c) {
    const mediump float t = c.x - c.z;
    return vec3(t + c.y, c.x + c.z, t - c.y);
}

// Catmull-Rom's 4 x 4 in five bilinear looks (its corners, a small share, left out).
mediump vec3 history_at(vec2 uv) {
    const float layer = float(v_layer);
    const vec2 p = uv * before.xy, last = before.xy - 0.5;
    if (reach.w < 0.5) return textureLod(u_history, vec3(clamp(p, vec2(0.5), last) * before.zw, layer), 0.0).rgb;
    const vec2 c = floor(p - 0.5) + 0.5, f = p - c;
    const vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f), w12 = w1 + w2;
    const vec2 at0 = max(c - 1.0, vec2(0.5)) * before.zw, at3 = min(c + 2.0, last) * before.zw, at12 = clamp(c + w2 / w12, vec2(0.5), last) * before.zw;
    const mediump float m = w12.x * w12.y, l = w0.x * w12.y, r = w3.x * w12.y, t = w12.x * w0.y, b = w12.x * w3.y;
    mediump vec3 sum = textureLod(u_history, vec3(at12, layer), 0.0).rgb * m;
    const mediump vec3 cl = textureLod(u_history, vec3(at0.x, at12.y, layer), 0.0).rgb, cr = textureLod(u_history, vec3(at3.x, at12.y, layer), 0.0).rgb;
    const mediump vec3 ct = textureLod(u_history, vec3(at12.x, at0.y, layer), 0.0).rgb, cb = textureLod(u_history, vec3(at12.x, at3.y, layer), 0.0).rgb;
    sum += cl * l + cr * r + ct * t + cb * b;
    return max(sum / (m + l + r + t + b), vec3(0.0));
}

#define LOOK(x, y) texelFetch(u_color, ivec3(clamp(here + ivec2(x, y), ivec2(part.xy), ivec2(part.zw)), v_layer), 0)

mediump vec3 seen(vec3 c) { return to_ycc(sqrt(max(c, vec3(0.0)))); }

void main() {
    const vec2 uv = gl_FragCoord.xy * size.zw;
#ifdef UPSCALE
    const highp vec2 from = uv * (part.zw - part.xy + 1.0) + up.xy;
    const ivec2 nearby = ivec2(floor(from)), here = nearby + ivec2(part.xy);
    const mediump vec2 off_by = vec2(nearby) + 0.5 - from; // the nearest sample from here
    const vec4 own = LOOK(0, 0);
#else
    const ivec2 here = ivec2(gl_FragCoord.xy) + ivec2(part.xy);
    const vec4 own = texelFetch(u_color, ivec3(here, v_layer), 0);
#endif
    mediump vec3 y = seen(own.rgb), c = max(from_ycc(y), vec3(0.0));
    float depth = own.a;
    if (share.z > 0.5) {
        const vec4 n = LOOK(0, -1), s = LOOK(0, 1), e = LOOK(1, 0), w = LOOK(-1, 0);
        const mediump vec3 yn = seen(n.rgb), ys = seen(s.rgb), ye = seen(e.rgb), yw = seen(w.rgb);
        const mediump vec3 mean = (y + yn + ys + ye + yw) * 0.2;
        const mediump vec3 dy = y - mean, dn = yn - mean, ds = ys - mean, de = ye - mean, dw = yw - mean;
        const mediump vec3 deviation = sqrt((dy * dy + dn * dn + ds * ds + de * de + dw * dw) * 0.2);
        // The samples around weighed by how far from this pixel's middle each was really taken.
#ifdef UPSCALE
        // (Five of them, or with the CORNERS nine: those cost four looks more of what is most of the pass, and add little.)
        const mediump vec4 g = exp(-up.z) * exp(-2.0 * up.z * vec4(-off_by.y, off_by.y, off_by.x, -off_by.x)); // over the nearest one's
        y += yn * g.x + ys * g.y + ye * g.z + yw * g.w;
        mediump float all_of = 1.0 + g.x + g.y + g.z + g.w;
#ifdef CORNERS
        const mediump vec4 k = g.xxyy * g.wzwz; // (a corner's weight: that of the way up or down times that of the way aside)
        y += seen(LOOK(-1, -1).rgb) * k.x + seen(LOOK(1, -1).rgb) * k.y + seen(LOOK(-1, 1).rgb) * k.z + seen(LOOK(1, 1).rgb) * k.w;
        all_of += k.x + k.y + k.z + k.w;
#endif
        y /= all_of;
        const mediump float counts = exp(-up.w * dot(off_by, off_by));
#else
        y = y * near.x + yn * near.y + ys * near.z + ye * near.w + yw * far.x + seen(LOOK(-1, -1).rgb) * corners.x + seen(LOOK(1, -1).rgb) * corners.y +
            seen(LOOK(-1, 1).rgb) * corners.z + seen(LOOK(1, 1).rgb) * corners.w;
        const mediump float counts = 1.0;
#endif
        c = max(from_ycc(y), vec3(0.0));
        // At an edge the nearest around: its history moves with what is in front. (Only there: along a floor the nearest
        // is always the same neighbor, and its little too much motion would add up over the frames blended.)
        const float nearest = max(max(n.a, s.a), max(e.a, w.a));
        vec2 beside = vec2(0.0); // (and what moves is looked up there: here its picture may have nothing yet)
        if (nearest > depth * 1.1) depth = nearest, beside = n.a == nearest ? vec2(0, -1) : s.a == nearest ? vec2(0, 1) : e.a == nearest ? vec2(1, 0) : vec2(-1, 0);
        const vec4 last = was_at[v_layer] * vec4(v_ndc, depth, 1.0);
        vec3 there = last.xyz / last.w;
        const vec3 stood = there;
        if (movers.x > 0.0) there = moved_from(u_movers, movers, uv + beside / (part.zw - part.xy + 1.0), float(v_layer), vec3(v_ndc, depth), there);
        const vec2 was = vec2(there.x, -there.y) * 0.5 + 0.5;
        if (last.w > 0.0 && all(greaterThanEqual(was, vec2(0.0))) && all(lessThanEqual(was, vec2(1.0)))) {
            // The same surface when one of the four depths there is what this one's was.
            const float expected = there.z;
            const vec4 off = abs(textureGather(u_history, vec3(clamp(was * before.xy, vec2(1.0), before.xy - 1.0) * before.zw, float(v_layer)), 3) - expected);
            const mediump float apart = min(min(off.x, off.y), min(off.z, off.w)) / max(expected, 1e-5);
            mediump float same = depth > 0.0 ? 1.0 - smoothstep(0.02, 0.06, apart) : 0.0, fresh = share.y;
            const bool moves = mover;
            if (moves) same = 1.0 - smoothstep(0.004, 0.015, apart); // (what moves passes close before itself: an arm, a lapel)
            if (left.x > 0.0) {
                // What a mover was in front of in the last frame: next to nothing of the history there is this surface's, though one
                // of the four depths may be, or all of them if the mover is seen through (the card's print over a hand). Only by movers:
                // elsewhere all is as it was. Behind one that is still there, it goes on being seen through it.
                const vec4 before_it = textureGather(u_left, vec3(clamp(was * left.xy, vec2(1.0), left.xy - 1.0) * left.zw, float(v_layer)), 3);
                bool covered = any(greaterThan(abs(before_it), vec4((moves ? 1.03 : 1.02) * expected)));
                // (That picture has only what was to be seen: solid, it was what this pixel showed, however near it lay. A thing on the floor left itself there.)
                if (!moves && !covered && screen == 0.0 && any(greaterThan(before_it, vec4(0.0))))
                    covered = any(bvec4(uvec4(greaterThan(before_it, vec4(0.0))) * uvec4(lessThan(textureGather(u_left, vec3(clamp(was * left.xy, vec2(1.0), left.xy - 1.0) * left.zw, float(v_layer)), 2), vec4(1.5))))); // (else a screen)
                if (covered) same = 0.0, fresh = 0.8;
            }
            const mediump float moving = min(length((was - uv) * size.xy) * motion.y, 1.0), still = same * mix(1.0, motion.w, moving) * (moves ? 1.0 - OWN_MOVES * min(length((there.xy - stood.xy) * size.xy) * 0.25, 1.0) : 1.0);
            const mediump vec3 most = deviation * mix(reach.y, reach.x, still) + reach.z * still;
            const mediump vec3 held = clamp(to_ycc(history_at(was)), mean - most, mean + most);
            c = max(from_ycc(mix(held, y, mix(fresh, max(mix(share.x * counts, motion.x, moving), screen), same))), vec3(0.0));
        }
    }
#ifndef HISTORY_ALONE
    mediump vec3 light = c * c;
#ifdef ADDED
    const mediump vec4 before_it = textureLod(u_added, vec3(gl_FragCoord.xy * size.zw * added.xy, float(v_layer)), 0.0);
    if (max(before_it.a, max(before_it.r, max(before_it.g, before_it.b))) > 0.002) light = through(light, before_it);
#endif
    o_color = vec4(share.w > 0.5 ? light : pow(light, vec3(1.0 / 2.2)), 1.0);
#endif
    o_history = vec4(c, depth);
}
