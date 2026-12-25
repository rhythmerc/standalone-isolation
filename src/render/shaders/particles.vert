#version 450
// The game's particles that its GPU moves by itself: where one is follows from the time, its own random number and the
// system's numbers alone. Worked out as its shaders do (docs/RENDERER.md "Particles"). Lit here, once a corner.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
#extension GL_GOOGLE_include_directive : require
#include "particles.glsl"
layout(location = 0) in float a_seed;
layout(set = 1, binding = 1) uniform Views { mat4 view_proj[2]; };
PARTICLES(set = 1);
struct Light { vec4 place, color; mediump vec4 direction, shape; vec4 more, across, up; }; // level.frag's
layout(std430, set = 0, binding = 0) readonly buffer Lights { Light lights[]; };
layout(std430, set = 0, binding = 1) readonly buffer Cells { uvec2 cells[]; };
layout(std430, set = 0, binding = 2) readonly buffer Lists { uvec4 lists[]; };
layout(location = 0) out vec4 v_color;
layout(location = 1) out vec4 v_uv; // in this picture of its film and in the next
layout(location = 2) out float v_mix;
layout(location = 3) out float v_depth;
layout(location = 4) flat out int v_view;

const float kRound = 6.2831853;

float fall_off(float d, float begin, vec2 more) {
    const float past = max(d - begin, 0.0);
    return (1.0 - smoothstep(0.0, 1.0, past / max(more.y - begin, 1e-4))) / (past * past + max(more.x, 1e-4));
}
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
        if (l.direction.w > 2.5) {
            const float ahead = -dot(way, l.direction.xyz);
            if (ahead <= l.up.w) continue;
            if (l.direction.w < 3.5) cone = smoothstep(0.0, 1.0, (ahead / d - l.shape.x) / max(l.shape.y - l.shape.x, 1e-4));
            else if (max(abs(dot(way, l.across.xyz)), abs(dot(way, l.up.xyz))) >= ahead) continue;
        }
        lit += min(l.color.rgb * (fall_off(d, l.color.w, l.more.xy) * cone), vec3(5000.0));
    }
    return lit;
}

void main() {
#ifdef MULTIVIEW
    const int view = int(gl_ViewIndex);
#else
    const int view = 0;
#endif
    const vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    v_color = vec4(0.0), v_uv = vec4(0.0), v_mix = v_depth = 0.0, v_view = view;
    gl_Position = vec4(0.0, 0.0, -1.0, 1.0);
    // Its random numbers, as the game has each.
    const float own = time.z;
    const vec4 a = fract(a_seed * vec4(125072.0, 66512.0, 82192.0, 51472.0) - own);
    const vec4 b = fract(a_seed * vec4(37072.0, 120528.0, 150832.0, 20336.0) + own);
    const vec2 c = fract(a_seed * own * vec2(115104.0, 150160.0));
    // How far through its life it is: one begins as the one before ends, but none after the system's end.
    const float whole = mix(life.x, life.y, c.x), first = b.z * whole, since = time.x - first;
    if (since <= 0.0 || floor((time.y - first) / whole) * whole + first <= time.x) return;
    const float part = fract(since / whole), t = part * whole;
    const float big = mix(mix(size.x, size.y, c.y), mix(size.z, size.w, c.y), part);
    if (big < 1e-4) return;

    vec3 from;
    const vec2 about = vec2(sin(b.x * kRound), cos(b.x * kRound));
    if (area.w > 1.5) {
        const float up = 2.0 * c.y - 1.0, left = 1.0 - a.x;
        from = vec3(about * sqrt(max(1.0 - up * up, 0.0)), up) * area.xyz * (1.0 - left * left * left);
    } else from = vec3(about * area.xy * (area.w > 0.5 ? 1.0 : 1.0 - (1.0 - a.x) * (1.0 - a.x)), (a.z - 0.5) * area.z);
    const mat3 turned = mat3(row0.xyz, row1.xyz, row2.xyz); // (its rows: a vector goes before it)
    vec3 at = from * turned + vec3(row0.w, row1.w, row2.w);
    const float pull = mix(fall.x, fall.y, b.y);
    vec3 goes = wind.xyz * (2.0 * t) - vec3(0.0, 2.0 * pull * t, 0.0);
    if (launch.w > 0.5) {
        const float round_ = (a_seed * 16.0 + own) * kRound, straight = 1.0 - 2.0 * mix(fall.z, fall.w, a.z), slowed = t * launch.z + 1.0;
        const vec3 thrown = vec3(vec2(sin(round_), cos(round_)) * sqrt(max(1.0 - straight * straight, 0.0)), straight) * turned * mix(launch.x, launch.y, a.w);
        at += thrown * (t / slowed);
        goes += thrown / (slowed * slowed);
    } else goes.y += 2.0 * a.y;
    at += wind.xyz * (t * t) - vec3(0.0, pull * t * t, 0.0);

    const float far = distance(at, middle.xyz);
    float seen = 1.0 - clamp((far - 0.9 * shape.y) / (0.1 * shape.y), 0.0, 1.0);
    if (near.y > 0.0) seen *= clamp((far - near.z) / (near.y - near.z), 0.0, 1.0);
    seen *= part < shape.z ? part / shape.z : part >= shape.w ? (1.0 - part) / (1.0 - shape.w) : 1.0;
    if (seen < 0.005) return;

    vec2 put = corner;
    if (upward.w > 0.5 && fract(c.x + a.y) > 0.5) put.x = 1.0 - put.x;
    if (upward.w > 1.5 && fract(b.x + a.y) > 0.5) put.y = 1.0 - put.y;
    put = vec2((put.x - 0.5) * shape.x, put.y - 0.5 - 0.5 * frames.w);
    vec3 x, y;
    if (across.w < 0.5) { // drawn out along its way
        y = goes;
        x = cross(goes, middle.xyz - at);
        x *= inversesqrt(max(dot(x, x), 1e-12));
    } else {
        if (across.w < 1.5) x = across.xyz, y = upward.xyz;
        else x = vec3(row0.x, row1.x, row2.x), y = normalize(cross(vec3(row0.z, row1.z, row2.z), x));
        const float spin = near.w * a.w * kRound + t * (mix(turn.x, turn.y, b.w) + (turn.z + turn.w * (2.0 * b.w - 1.0)) / (1.0 + t * near.x));
        put = vec2(put.x * cos(spin) - put.y * sin(spin), put.y * cos(spin) + put.x * sin(spin));
    }
    gl_Position = view_proj[view] * vec4(at - (x * put.x + y * put.y) * big, 1.0);
    v_depth = gl_Position.z;
    v_color = vec4(light_at(at) * (mix(life.z, life.w, part) * middle.w), seen);
    v_uv = vec4(corner, corner);
    if (frames.x > 0.5) {
        const float through = frames.x * part * frames.z, now = floor(through), wide = floor(frames.x / frames.y);
        const vec2 k = mod(vec2(now, now + 1.0), frames.x), row = floor(k / wide), column = k - row * wide;
        v_uv = vec4((corner.x + column.x) / wide, (corner.y + row.x) / frames.y, (corner.x + column.y) / wide, (corner.y + row.y) / frames.y);
        v_mix = through - now;
    }
}
