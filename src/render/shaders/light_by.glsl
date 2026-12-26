// All the light that comes by a place, for what is lit at its corners (particles, a visor's dirt). Before it: grid_origin and grid_size, level.frag's.
// LAMP_SHADOWS: for a shader that wants the lamps' shadows and the pictures in their beams too: whether the shadows fall now.
layout(set = 0, binding = 0) uniform mediump sampler2D t_bounce;
#ifdef LAMP_SHADOWS
layout(set = 0, binding = 1) uniform mediump sampler2DArrayShadow t_shadows; // level.frag's, as the next
layout(set = 0, binding = 2) uniform mediump sampler2DShadow t_torch;
layout(set = 0, binding = 3) uniform mediump sampler2D t_gobos;
#include "shadow.glsl"
#define LIGHT_BUFFERS 4
#else
#define LIGHT_BUFFERS 1
#endif
struct Light { vec4 place, color; mediump vec4 direction, shape; vec4 more, across, up; }; // level.frag's
layout(std430, set = 0, binding = LIGHT_BUFFERS) readonly buffer Lights { Light lights[]; };
layout(std430, set = 0, binding = LIGHT_BUFFERS + 1) readonly buffer Cells { uvec2 cells[]; };
layout(std430, set = 0, binding = LIGHT_BUFFERS + 2) readonly buffer Lists { uvec4 lists[]; };

float fall_off(float d, float begin, vec2 more) {
    const float past = max(d - begin, 0.0);
    return (1.0 - smoothstep(0.0, 1.0, past / max(more.y - begin, 1e-4))) / (past * past + max(more.x, 1e-4));
}
// And what the surfaces about pass on, where a system or a helmet is (BounceLight::follow; w: how much of it).
vec3 light_around(vec4 place) { return place.x >= 0.0 ? textureLod(t_bounce, place.xy, 0.0).rgb * place.w : vec3(0.0); }
// All the light that comes by, from wherever: a drop has no side.
vec3 light_at(vec3 at) {
    vec3 lit = vec3(0.0);
    const ivec3 cell = ivec3(floor((at - grid_origin.xyz) / grid_origin.w));
    if (any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, grid_size.xyz))) return lit;
    const uvec2 list = cells[cell.x + grid_size.x * (cell.y + grid_size.y * cell.z)];
    for (uint i = 0u; i < list.y; ++i) {
        const uvec4 entry = lists[list.x + i];
        const vec3 off = uintBitsToFloat(entry.xyz) - at;
        const float ball = unpackHalf2x16(entry.w).x;
        if (dot(off, off) >= ball * ball) continue;
        const Light l = lights[entry.w >> 16];
        vec3 way = l.place.xyz - at;
        if (l.direction.w < 1.5) way -= l.direction.xyz * clamp(dot(way, l.direction.xyz), -l.shape.x, l.shape.x); // (a strip: from its nearest point)
        const float d = max(length(way), 1e-2);
        if (d >= l.more.y) continue;
        float cone = 1.0;
        vec3 beam = vec3(1.0);
        if (l.direction.w > 2.5) {
            const float ahead = -dot(way, l.direction.xyz);
            if (ahead <= l.up.w) continue;
            if (l.direction.w < 3.5) cone = smoothstep(0.0, 1.0, (ahead / d - l.shape.x) / max(l.shape.y - l.shape.x, 1e-4));
            else if (max(abs(dot(way, l.across.xyz)), abs(dot(way, l.up.xyz))) >= ahead) continue;
#ifdef LAMP_SHADOWS
            if (l.across.w > 0.5) { // (level.frag's)
                const vec2 p = vec2(-dot(way, l.across.xyz), dot(way, l.up.xyz)) / ahead;
                if (max(abs(p.x), abs(p.y)) >= 1.0) continue;
                const float number = floor(l.across.w) - 1.0;
                const vec3 g = textureLod(t_gobos, (vec2(mod(number, 8.0), floor(number / 8.0)) + clamp(p * 0.5 + 0.5, 0.5 / 128.0, 1.0 - 0.5 / 128.0)) / 8.0, 0.0).rgb;
                beam = g * g;
            }
            if (LAMP_SHADOWS && l.more.z != 0.0) { // (it is in the air: nothing of its own to be kept off)
                const vec3 m = shadow_at(way, vec3(0.0), l.across.xyz, l.up.xyz, l.direction.xyz, l.up.w, l.place.w);
                cone *= l.more.z < 0.0 ? texture(t_torch, m) : texture(t_shadows, vec4(m.xy, l.more.z - 1.0, m.z));
                if (cone <= 0.0) continue;
            }
#else
            if (l.across.w > 0.5) cone *= fract(l.across.w); // (of the picture in its beam its mean)
#endif
        }
        lit += min(l.color.rgb * (fall_off(d, l.color.w, l.more.xy) * cone), vec3(5000.0)) * beam;
    }
    return lit;
}
