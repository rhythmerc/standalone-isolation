#version 450
// A level's surfaces lit by its lights, found through a grid of cells over the world. The materials' and lights' rules
// are the game's (docs/RENDERER.md). CUTOUT: alpha tested.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
layout(location = 0) in vec3 v_pos;
layout(location = 1) in vec3 v_normal;
layout(location = 2) in vec4 v_tangent;
layout(location = 3) in vec2 v_uv;
layout(location = 4) in vec4 v_color;
layout(location = 5) in vec4 v_scale;
layout(location = 6) in vec2 v_weight;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D t_diffuse;
layout(set = 2, binding = 1) uniform sampler2D t_normal;
layout(set = 2, binding = 2) uniform sampler2D t_specular;
layout(set = 2, binding = 3) uniform sampler2D t_alpha;
layout(set = 2, binding = 4) uniform sampler2D t_dirt;
layout(set = 2, binding = 5) uniform sampler2D t_noise; // breaks the dirt's edge up
layout(set = 2, binding = 6) uniform sampler2D t_gobos; // the pictures in spotlights' beams, 8 x 8 of 128 texels

struct Light {
    vec4 place;     // position, how far it reaches
    vec4 color;     // color, where the fall begins
    vec4 direction; // a spot's way or a strip's line; the type (4: a spot with four sides)
    vec4 shape;     // cosines of the outer and inner half angles (a strip: half its length), softness, gloss scale (0: no specular)
    vec4 more;      // defocus, where it ends
    vec4 across;    // a spot's: with `up`, -1 to 1 over its beam a metre ahead; its picture's number from 1, or none
    vec4 up;        // and how near it begins
};
layout(std430, set = 2, binding = 7) readonly buffer Lights { Light lights[]; };
layout(std430, set = 2, binding = 8) readonly buffer Cells { uvec2 cells[]; }; // first, count
layout(std430, set = 2, binding = 9) readonly buffer Lists { uint lists[]; };

layout(set = 3, binding = 0) uniform Frame {
    vec4 eye[2]; // w: the pictures' mip bias; 1: the depth goes into the alpha of what is not blended
    vec4 grid_origin; // and a cell's size
    ivec4 grid_size;
    vec4 look; // exposure, ambient, 1: the target encodes sRGB itself, 1: albedo alone
};
layout(set = 3, binding = 1) uniform Material {
    vec4 tint;     // and the diffuse UV scale
    vec4 shine;    // reflectance, UV scale, gloss, fresnel
    vec4 numbers;  // UV scales of the normal and the alpha map, opacity, a pane's lightness
    vec4 emission; // color
    vec4 glass;    // a pane's tint and density
    vec4 dirt;     // UV scale, its noise's, how much it is there or how much it dulls (DIRT_OVER, else), how dark it is where little light gets
    vec4 shade;    // the color where little light gets; the noise's strength
    uvec4 flags;
};
const uint NORMAL = 1u, DIELECTRIC = 2u, METAL_MASK = 4u, EMISSIVE = 8u, ALPHA_MAP = 16u, ALPHA_RED = 32u, GLASS = 64u, VERTEX_COLOR = 128u, GRAY = 256u, BLENDED = 512u, EYE = 1024u, DIRT = 2048u, DIRT_OVER = 4096u, NOISE = 8192u, SHADED = 16384u, NOISE_CUTS = 32768u, VERTEX_ALPHA = 65536u, DECAL_CUTS = 131072u, COATED = 262144u;

float brightness(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
float squared(float x) { return x * x; }

// GGX as the game has it: no 1 / pi, its lights are set for that.
float lobe(float n_h, float gloss) {
    const float a = 0.75 - 0.75 * gloss, a2 = max(a * a, 1e-4);
    return a2 / squared(n_h * n_h * (a2 - 1.0) + 1.0);
}

float fall_off(float d, float begin, vec2 more) {
    const float past = max(d - begin, 0.0);
    return (1.0 - smoothstep(0.0, 1.0, past / max(more.y - begin, 1e-4))) / (past * past + max(more.x, 1e-4));
}

// The angle to a strip's end, about.
float angle_to(float along, float away) { return sign(along) * (1.0 - (away - abs(along)) / (away + abs(along))) * 0.785398; }

void main() {
#ifdef MULTIVIEW
    const vec3 eye_at = eye[gl_ViewIndex].xyz;
#else
    const vec3 eye_at = eye[0].xyz;
#endif
    const uint has = flags.x;
    const vec4 texel = texture(t_diffuse, v_uv * tint.w, eye[0].w);
    vec3 albedo = texel.rgb * texel.rgb;
    if ((has & GRAY) != 0u) albedo = vec3(brightness(albedo));
    if ((has & EYE) != 0u) { // the iris on the white: its picture's red, green and blue are each a tint's share
        const vec2 at = (v_uv - 0.5) / emission.w;
        const vec3 share = texture(t_alpha, at + 0.5, eye[0].w).rgb;
        const vec3 iris = numbers.rgb * share.r * share.r + emission.rgb * share.g * share.g + glass.rgb * share.b * share.b;
        albedo = mix(iris, albedo, smoothstep(0.5 * (1.0 - glass.w), 0.5, length(at)));
    }
    albedo *= tint.rgb * v_scale.rgb;
    float alpha = texel.a;
    if ((has & VERTEX_COLOR) != 0u) albedo *= v_color.rgb;
    if ((has & ALPHA_MAP) != 0u) {
        const vec4 a = texture(t_alpha, v_uv * numbers.y, eye[0].w);
        alpha = (has & ALPHA_RED) != 0u ? a.r : a.a;
    }
    const float whole = (has & ALPHA_MAP) != 0u ? 1.0 : alpha;
    alpha *= numbers.z * v_scale.a;
    // Dirt, by the vertex color's red and green (1: clean) and a noise about its edge. It dims what it is on, or (DIRT_OVER) lies on it.
    const float weight = v_weight.x;
    float clean = weight, covered = 0.0;
    vec2 kept = vec2(1.0); // of the reflectance and the gloss
    if ((has & NOISE) != 0u) clean = clamp((texture(t_noise, v_uv * dirt.y, eye[0].w).r * 2.0 - 1.0) * v_weight.y * shade.w + weight, 0.0, 1.0);
    if ((has & NOISE_CUTS) != 0u) alpha *= clean;
    if ((has & DECAL_CUTS) != 0u && whole * dirt.z * v_scale.a * ((has & NOISE_CUTS) != 0u ? clean : 1.0) < 0.5) alpha = 0.0; // (before a picture of its own, and how opaque it is)
    if ((has & VERTEX_ALPHA) != 0u) alpha *= v_color.a;
    const vec3 lightless = (has & SHADED) != 0u ? mix(shade.rgb, vec3(1.0), v_color.b) : vec3(1.0);
    albedo *= lightless;
    if ((has & DIRT) != 0u) {
        vec4 d = texture(t_dirt, v_uv * dirt.x, eye[0].w);
        d.rgb *= d.rgb;
        if ((has & DIRT_OVER) != 0u) {
            covered = (1.0 - clean) * (1.0 - weight) * d.a * dirt.z;
            albedo = mix(albedo, d.rgb * (1.0 + dirt.w * (lightless - 1.0)), covered);
            const float left = 1.0 - covered;
            kept = vec2(left * left * left, 1.0 - 0.3 * covered);
            if ((has & GLASS) != 0u) alpha = mix(alpha, 1.0, covered);
        } else {
            d.rgb = mix(d.rgb, vec3(1.0), clean * weight);
            albedo *= d.rgb;
            kept.x = pow(max(d.g, 1e-4), dirt.z);
        }
    }
#ifdef CUTOUT
    if (alpha < 0.5) discard;
#endif
    const vec3 to_eye = normalize(eye_at - v_pos);
    const vec3 flat_n = normalize(v_normal);
    vec3 n = flat_n;
    if ((has & NORMAL) != 0u) {
        const vec3 t = normalize(v_tangent.xyz + vec3(1e-6));
        const vec3 b = cross(t, n) * v_tangent.w;
        const vec2 xy = texture(t_normal, v_uv * numbers.x, eye[0].w).rg * 2.0 - 1.0;
        n = normalize(t * xy.x + b * xy.y + n * sqrt(max(1.0 - dot(xy, xy), 0.0)));
    }
    if (dot(flat_n, to_eye) < 0.0) n = -n; // (a double sided surface's back)

    // Specular: red the reflectance, green the gloss, blue (METAL_MASK) how much it is metal.
    const vec3 s = texture(t_specular, v_uv * shine.y, eye[0].w).rgb;
    const float reflectance = clamp(s.r * shine.x, 0.0, 1.0) * kept.x, gloss = min(s.g * shine.z, 0.996) * kept.y;
    const float metal = (has & METAL_MASK) != 0u ? s.b : (has & DIELECTRIC) != 0u ? 0.0 : 1.0;
    // How much is mirrored, by the game's table (its fresnel_lut, met to about 0.02): a plastic only a tenth of its
    // reflectance or less but for its edges, a metal all of it.
    const float aslant = 1.0 - clamp(dot(n, to_eye), 0.0, 1.0), aslant4 = squared(squared(aslant));
    const float of_plastic = reflectance * (0.04 + 0.064 * gloss) + (0.2 + 0.4 * gloss * gloss * gloss) * aslant4 * shine.w;
    const float of_metal = reflectance + 0.49 * (1.0 - reflectance) * aslant4 * aslant * shine.w;
    const float mirror = clamp(mix(of_plastic, of_metal, metal), 0.0, 1.0) * lightless.g;
    const vec3 hue = albedo / max(max(albedo.r, albedo.g), max(albedo.b, 1e-4));
    if ((has & COATED) != 0u) { // a gloss over the color: seen aslant, light has come further through it
        const float c = dot(n, to_eye);
        albedo = pow(max(albedo, vec3(1e-6)), vec3(0.5 + 0.5 * inversesqrt(1.0 - 0.444444 * clamp(1.0 - c * c, 0.0, 1.0))));
    }
    vec3 diffuse = mix(albedo * (1.0 - mirror), hue * 0.03125, squared(squared(metal)));
    const vec3 reflected = mix(vec3(1.0), hue, metal) * mirror;

    vec3 lit = vec3(look.y) * (0.75 + 0.25 * n.y);
    vec3 gleam = vec3(0.0);
    const ivec3 cell = ivec3(floor((v_pos - grid_origin.xyz) / grid_origin.w));
    if (look.w < 0.5 && all(greaterThanEqual(cell, ivec3(0))) && all(lessThan(cell, grid_size.xyz))) {
        const uvec2 list = cells[cell.x + grid_size.x * (cell.y + grid_size.y * cell.z)];
        for (uint i = 0u; i < list.y; ++i) {
            const uint id = lists[list.x + i];
            const vec4 place = lights[id].place; // (alone first: most of a cell's lights end before here)
            const vec3 way = place.xyz - v_pos;
            if (dot(way, way) >= place.w * place.w) continue;
            // (Each number is read when it is wanted, what turns a light away first: most lights here miss the pixel.)
            const vec4 direction = lights[id].direction, shape = lights[id].shape;
            const float gloss_here = gloss * shape.w;
            if (direction.w < 1.5) { // a strip
                const Light l = lights[id];
                const vec3 a = l.direction.xyz;
                const float along = dot(way, a), half_length = l.shape.x;
                const vec3 out_way = way - a * along;
                const float away = max(length(out_way), 1e-3), d = length(vec2(along - clamp(along, -half_length, half_length), away));
                if (d >= l.more.y) continue;
                const vec3 q = out_way / away;
                const float n_q = dot(n, q), n_a = dot(n, a);
                // The part of it above the surface.
                const float crossing = abs(n_a) > 1e-4 ? clamp(-(n_a * along + n_q * away) / n_a, -half_length, half_length) : 0.0;
                const float from = n_a > 1e-4 ? crossing : -half_length, to = n_a < -1e-4 ? crossing : half_length;
                if (from >= to) continue;
                const float s1 = along + from, s2 = along + to;
                const float facing = max(n_q * (angle_to(s2, away) - angle_to(s1, away)) + n_a * 0.5 * log2((s2 * s2 + away * away) / max(s1 * s1 + away * away, 0.001)), 0.0);
                const vec3 light = l.color.rgb * (fall_off(d, l.color.w, l.more.xy) * facing);
                lit += light;
                if (l.shape.w > 0.0) {
                    const vec3 r = reflect(-to_eye, n);
                    const float a_r = dot(a, r);
                    const float best = clamp((dot(way, r) * a_r - along) / max(1.0 - a_r * a_r, 1e-3), from, to);
                    const vec3 w = normalize(way + a * best);
                    gleam += light * (lobe(dot(n, normalize(w + to_eye)), gloss_here) * max(dot(n, w), 0.0));
                }
                continue;
            }
            const float d = length(way);
            const vec3 w = way / max(d, 1e-4);
            const float n_l = dot(n, w);
            if (n_l <= 0.0 && shape.z <= 0.0) continue; // (turned away, and lets no light through)
            const vec4 more = lights[id].more;
            if (d >= more.y) continue;
            vec4 color = lights[id].color;
            float cone = 1.0;
            if (direction.w > 2.5) {
                const vec4 up = lights[id].up;
                const float ahead = -dot(way, direction.xyz);
                if (ahead <= up.w) continue;
                if (direction.w < 3.5) {
                    cone = smoothstep(0.0, 1.0, (ahead / max(d, 1e-4) - shape.x) / max(shape.y - shape.x, 1e-4));
                    if (cone <= 0.0) continue;
                }
                const vec4 across = lights[id].across;
                if (direction.w > 3.5 || across.w > 0.5) {
                    const vec2 at = vec2(-dot(way, across.xyz), dot(way, up.xyz)) / ahead;
                    if (max(abs(at.x), abs(at.y)) >= 1.0) continue;
                    if (across.w > 0.5) {
                        const float number = across.w - 1.0;
                        const vec3 g = textureLod(t_gobos, (vec2(mod(number, 8.0), floor(number / 8.0)) + clamp(at * 0.5 + 0.5, 0.5 / 128.0, 1.0 - 0.5 / 128.0)) / 8.0, 0.0).rgb;
                        color.rgb *= g * g;
                    }
                }
            }
            const float fall = fall_off(d, color.w, more.xy) * cone;
            if (fall <= 0.0) continue;
            float facing = clamp(n_l, 0.0, 1.0);
            if (shape.z > 0.0) { // light through a little
                const float k = clamp((n_l + 0.25 * shape.z) / (1.0 + 0.25 * shape.z), 1e-3, 1.0);
                facing = k * exp(shape.z * (1.0 - 1.0 / k));
            }
            lit += color.rgb * (fall * facing);
            if (shape.w > 0.0 && n_l > 0.0) gleam += color.rgb * (fall * n_l * lobe(dot(n, normalize(w + to_eye)), gloss_here));
        }
    }
    float cover = 1.0;
    if ((has & GLASS) != 0u && (has & BLENDED) != 0u) {
        // A pane: what comes through it is tinted and dimmed, dirt covers it. (Its color comes ready for its cover.)
        const float n_v = clamp(dot(n, to_eye), 0.0, 1.0);
        const vec3 straight = pow(max(glass.rgb, vec3(0.001)), vec3(glass.w)), through = pow(straight, vec3(1.0 / (n_v * n_v * 0.255 + 0.745)));
        diffuse += through * ((1.0 - alpha) * (1.0 - brightness(straight)) * (1.0 - mirror) * numbers.w);
        cover = mix(1.0 - brightness(through) * (1.0 - mirror), 1.0, alpha);
    } else if ((has & BLENDED) != 0u) {
        cover = clamp(alpha, 0.0, 1.0);
        diffuse *= cover;
        gleam *= cover;
    }
    vec3 color = (diffuse * lit + reflected * gleam) * look.x;
    if ((has & EMISSIVE) != 0u) color += diffuse * emission.rgb * (alpha * look.x);
    if (look.w > 0.5) color = albedo * cover;
    else color = color * (2.51 * color + 0.03) / (color * (2.43 * color + 0.59) + 0.14);
    if (look.z < 0.5) color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    o_color = vec4(color, eye[1].w > 0.5 && (has & BLENDED) == 0u ? gl_FragCoord.z : cover);
}
