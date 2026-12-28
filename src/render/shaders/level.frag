#version 450
// A level's surfaces lit by its lights, found through a grid of cells over the world. The materials' and lights' rules
// are the game's (docs/RENDERER.md). CUTOUT: alpha tested. WHOLE: panes and eyes too.
//
// Registers are what this shader is held by on the Quest (docs/RENDERER.md "Registers"; tools/shader-stats.py counts them).
// So colors and shares are in half precision; places, coordinates, distances, normals and the highlight's narrow curve in
// full (normals in half made highlights grainy). In half nothing goes over 65504 (what may is held down first) and what is under 6e-5 is 0.
#ifdef MULTIVIEW
#extension GL_EXT_multiview : require
#endif
#extension GL_EXT_texture_shadow_lod : require
#extension GL_GOOGLE_include_directive : require
precision highp float;
#define half mediump float
#define half2 mediump vec2
#define half3 mediump vec3
#define half4 mediump vec4
layout(location = 0) in vec3 v_pos;
layout(location = 1) in vec3 v_normal; // (in full: polished glass showed its steps in half)
layout(location = 2) in mediump vec4 v_tangent;
layout(location = 3) in vec2 v_uv;
layout(location = 4) in mediump vec4 v_color;
layout(location = 5) in mediump vec4 v_scale;
layout(location = 6) in mediump vec2 v_weight;
layout(location = 7) flat in ivec2 v_room; // and how it glows (level_renderer.cpp, packed())
layout(location = 8) in vec2 v_lightmap; // below 0: none
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform mediump sampler2D t_diffuse;
layout(set = 2, binding = 1) uniform mediump sampler2D t_normal;
layout(set = 2, binding = 2) uniform mediump sampler2D t_specular;
layout(set = 2, binding = 3) uniform mediump sampler2D t_alpha;
layout(set = 2, binding = 4) uniform mediump sampler2D t_dirt;
layout(set = 2, binding = 5) uniform mediump sampler2D t_noise; // breaks the dirt's edge up
layout(set = 2, binding = 6) uniform mediump sampler2D t_gobos; // the pictures in spotlights' beams, 8 x 8 of 128 texels
layout(set = 2, binding = 7) uniform mediump samplerCubeArray t_cubes; // the rooms', then the materials' own
layout(set = 2, binding = 8) uniform mediump sampler2D t_bounce; // what light the other surfaces pass on to here (bounce_texels.comp)
layout(set = 2, binding = 9) uniform mediump sampler2D t_way;    // where from; w: how much of it from everywhere, below 0 for things
layout(set = 2, binding = 10) uniform mediump sampler2DArrayShadow t_shadows; // the lamps' maps (render/shadow_maps.h)
layout(set = 2, binding = 11) uniform mediump sampler2DArrayShadow t_torch;   // the torch's
layout(set = 2, binding = 12) uniform mediump sampler3D t_grade; // light -> what is shown (render/grade.h)
#include "tone.glsl"

struct Light {
    vec4 place;             // position, how far it reaches
    vec4 color;             // color (some lamps' is over half precision's most: times the fall first), where the fall begins
    mediump vec4 direction; // a spot's way or a strip's line; the type (4: a spot with four sides)
    mediump vec4 shape;     // cosines of the outer and inner half angles (a strip: half its length), softness, gloss scale (0: no specular)
    vec4 more;              // defocus, where it ends; its map: 1 and up, -1 the torch's, 0 none; how far off a surface that is asked, a metre ahead
    vec4 across;            // a spot's: with `up`, -1 to 1 over its beam a metre ahead; its picture's number from 1, or none
    vec4 up;                // and how near it begins
};
layout(std430, set = 2, binding = 13) readonly buffer Lights { Light lights[]; };
layout(std430, set = 2, binding = 14) readonly buffer Cells { uvec2 cells[]; }; // first, count
layout(std430, set = 2, binding = 15) readonly buffer Lists { uvec4 lists[]; }; // a cell's lights: the ball that holds all it lights (its radius in half precision, the lower 16 bits of w), the light's number above
struct Room { vec4 at, low, high; mediump vec4 color; }; // where its cube was taken (w: its walls are known), its walls, its color and glow
layout(std430, set = 2, binding = 16) readonly buffer Rooms { Room rooms[]; }; // as in t_cubes

layout(set = 3, binding = 0) uniform Frame {
    vec4 eye[2]; // w: the pictures' mip bias; 1: the depth goes into the alpha of what is not blended
    vec4 grid_origin; // and a cell's size
    ivec4 grid_size; // and reflections: 0 none, 1 as if far away, 2 as if on the room's walls
    mediump vec4 look; // exposure, ambient, 1: the target encodes sRGB itself, 1: albedo alone
    mediump vec4 round; // the light that goes round: how strong (0: none, the ambient instead), the ambient beside it; how far apart a shadow's texels are asked (0: once); how much what can be used glows now
    mediump vec4 button;  // how much a button for a finger shines now; what has to be found; what goes into her pockets, at rest; which of the frames that are added up this is, 0: none are (temporal.h)
    vec4 cue;             // where what has to be found shines, fading out so far off (0: all of it)
    vec4 window[3];       // INSIDE: from the world to where that window is a circle of radius 1 in the plane 0; the head's side is above that
};
layout(set = 3, binding = 1) uniform Material {
    vec4 tint;     // and the diffuse UV scale
    vec4 shine;    // reflectance, UV scale, gloss, fresnel
    vec4 numbers;  // UV scales of the normal and the alpha map, opacity, a pane's lightness
    mediump vec4 emission; // color, and how strong a placement's own is
    mediump vec4 glass;    // a pane's tint and density
    vec4 dirt;     // UV scale, its noise's, how much it is there or how much it dulls (DIRT_OVER, else), how dark it is where little light gets
    mediump vec4 shade;    // the color where little light gets; the noise's strength
    uvec4 flags;   // and its own cube's number, how much of what it mirrors is light by itself, how strong that is
};
const uint NORMAL = 1u, DIELECTRIC = 2u, METAL_MASK = 4u, EMISSIVE = 8u, ALPHA_MAP = 16u, ALPHA_RED = 32u, GLASS = 64u, VERTEX_COLOR = 128u, GRAY = 256u, BLENDED = 512u, EYE = 1024u, DIRT = 2048u, DIRT_OVER = 4096u, NOISE = 8192u, SHADED = 16384u, NOISE_CUTS = 32768u, VERTEX_ALPHA = 65536u, DECAL_CUTS = 131072u, COATED = 262144u, MIRRORS = 524288u, SHADE_MAP = 1u << 20, WORN = 1u << 21, FUZZ = 1u << 22, DOMED = 1u << 23, ADDS = 1u << 24;

half brightness(half3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
// What a form of this shader may be asked for (LevelRenderer's kForms sets these as it is made, and the driver leaves the rest of the code out): the materials' flags, and strips.
#ifndef MAY
layout(constant_id = 0) const uint MAY = 0xFFFFFFFFu;
layout(constant_id = 1) const uint STRIPS = 1u;
layout(constant_id = 2) const uint INSIDE = 0u; // 1: of a helmet on the player's head: lamps get in by its window
#endif

// How much of a lamp that way gets in by the window: the shell and the head are before the others. The edge is soft, as no lamp is a point. And it is a part of it only:
// in full the panels below the eyes went white under a lamp near by (docs/RENDERER.md, "The visor").
// Some gets about in there whichever way the lamp is: without that the helmet went from yellow to black as the head turned.
#define IN_HELMET 0.07
#define ABOUT_HELMET 0.012
half let_in(vec3 way) {
    const vec4 at = vec4(v_pos, 1.0);
    const vec3 from = vec3(dot(window[0], at), dot(window[1], at), dot(window[2], at)), to = vec3(dot(window[0].xyz, way), dot(window[1].xyz, way), dot(window[2].xyz, way));
    if (to.z >= -1e-4) return ABOUT_HELMET;
    return mix(IN_HELMET, ABOUT_HELMET, smoothstep(0.4, 1.6, length(from.xy + to.xy * (max(from.z, 0.0) / -to.z))));
}

float squared(float x) { return x * x; }
half fourth(half x) { half two = x * x; return two * two; }
vec3 unit(vec3 d) { return d * inversesqrt(max(dot(d, d), 1e-4)); } // (what is given in half precision may be all but 0)

// GGX as the game has it: no 1 / pi, its lights are set for that.
float lobe(float n_h, half gloss) {
    const float a = 0.75 - 0.75 * gloss, a2 = max(a * a, 1e-4);
    return a2 / squared(n_h * n_h * (a2 - 1.0) + 1.0);
}

// One light's highlight: worked out in full and held down before it is half precision. An infinite number is not to be made
// at all: the Quest's GPU keeps no promise of what becomes of it (holding it down afterwards left red spots).
half3 shine_of(vec3 light, float much) { return min(light * min(much, 5000.0), vec3(2000.0)); }

#include "shadow.glsl"
// Four places about it, each its four nearest texels mixed: some sixteen, as the game has it. (One after another
// in a loop: a tenth fewer instructions than written out for both.)
half shadow_of(vec3 at, float map) {
    const bool torch = map < 0.0;
    const float apart = round.z / (torch ? float(textureSize(t_torch, 0).x) : 512.0);
    const int places = apart > 0.0 ? 4 : 1;
    vec2 o = vec2(apart, apart * 0.5);
    half open = 0.0;
    for (int k = 0; k < places; k++) {
        const vec2 p = at.xy + o;
        open += torch ? textureLod(t_torch, vec4(p, 0.0, at.z), 0.0) : textureLod(t_shadows, vec4(p, map - 1.0, at.z), 0.0);
        o = vec2(-o.y, o.x); // a quarter round
    }
    return places == 4 ? open * 0.25 : open;
}

float fall_off(float d, float begin, vec2 more) {
    const float past = max(d - begin, 0.0);
    return (1.0 - smoothstep(0.0, 1.0, past / max(more.y - begin, 1e-4))) / (past * past + max(more.x, 1e-4));
}

// The angle to a strip's end, about.
half angle_to(half along, half away) { return sign(along) * (1.0 - (away - abs(along)) / (away + abs(along))) * 0.785398; }

#ifdef HAIR
// Hair as the game has it (docs/RENDERER.md, "Hair"): light goes round a strand and through it, so what counts is how light and eye lie to it. Its numbers are data/hair_shading_settings.txt's.
struct Strand { vec3 along, across; half3 dark; half3 hue; float eye; half shine; }; // across: the eye's way, square to the strand; dark: log2 of half its color; eye: the angle it is seen at
float angle_of(float s) { // asin, met to 0.0002
    const float a = min(abs(s), 1.0);
    return sign(s) * (1.570796 - sqrt(1.0 - a) * (((-0.018729 * a + 0.074261) * a - 0.212114) * a + 1.570729));
}
half3 through(Strand h, half n_l) { // what comes out all about: the further through the hair, the darker and the more its own color
    const half far = max(1.0 - n_l, 0.0), hid = max(0.526667 - n_l, 0.0);
    return exp2(h.dark * (1.24 + 1.50667 * far * far) - 13.35 * hid * hid) * 2.0;
}
half3 along_strand(Strand h, vec3 w, half n_l) { // two gleams: off the strand, white and narrow; and from inside it, wide and of its color
    const float s = dot(w, h.along), at = 0.5 * (angle_of(s) + h.eye);
    const float white = 0.70998 * exp(-339.16 * squared(at + 0.022398)), own = 2.90562 * exp(-26.524 * squared(at - 0.033598));
    const float round_it = sqrt(clamp(0.5 + 0.5 * dot(unit(w - h.along * s), h.across), 0.0, 1.0)), hid = max(0.526667 - n_l, 0.0);
    return (vec3(white) + h.hue * own) * (h.shine * round_it * exp2(-64.08 * hid * hid) / (8.0 * sqrt(max(1.0 - s * s, 1e-4))));
}
#endif

void main() {
#ifdef MULTIVIEW
    const vec3 eye_at = eye[gl_ViewIndex].xyz;
#else
    const vec3 eye_at = eye[0].xyz;
#endif
#ifdef HAIR
    const uint has = NORMAL | DIELECTRIC;
#elif defined(WHOLE)
    const uint has = flags.x & MAY;
#else
    const uint has = flags.x & MAY & ~(GLASS | EYE); // (known as it is compiled, so that their code is left out)
#endif
    const half4 texel = texture(t_diffuse, v_uv * tint.w, eye[0].w);
#ifdef WHOLE
    if ((has & ADDS) != 0u) { // a small lamp's light on its own housing, whose color comes with it (LevelRenderer::find_housings)
        const half3 root = unpackUnorm4x8(uint(v_room.y)).rgb;
        half3 more = toned(texel.rgb * v_color.rgb * root * root * look.x);
        if (look.z < 0.5) more = pow(clamp(more, 0.0, 1.0), vec3(1.0 / 2.2));
        o_color = vec4(look.w > 0.5 ? vec3(0.0) : more, 0.0);
        return;
    }
#endif
#ifdef HAIR
    const half3 pale = clamp(texel.rgb * dirt.x + (1.0 - dirt.x), 0.0, 1.0); // (how much its picture says)
    half3 albedo = pale * pale * v_color.rgb;
#else
    half3 albedo = texel.rgb * texel.rgb;
#endif
    // What it gives by itself: its placement's own, or its material's. Its picture may give brightness alone, and this the color.
    half3 emits = emission.rgb, tinted = tint.rgb;
    if ((has & EMISSIVE) != 0u) {
        const uint own = uint(v_room.y);
        bool gray = (has & GRAY) != 0u;
        if (own != 0u) {
            const half3 root = unpackUnorm4x8(own).rgb;
            gray = own >> 31 != 0u;
            emits = root * root * (exp2(float(int(own >> 24 & 63u) - 32) * 0.25) * ((own >> 30 & 1u) != 0u ? 1.0 : emission.w));
        }
        if (gray) albedo = vec3(brightness(albedo)), tinted = vec3(1.0);
    }
    if ((has & EYE) != 0u) { // the iris on the white: its picture's red, green and blue are each a tint's share
        const vec2 at = (v_uv - 0.5) / emission.w;
        const half3 share = texture(t_alpha, at + 0.5, eye[0].w).rgb;
        const half3 iris = numbers.rgb * share.r * share.r + emission.rgb * share.g * share.g + glass.rgb * share.b * share.b;
        albedo = mix(iris, albedo, smoothstep(0.5 * (1.0 - glass.w), 0.5, length(at)));
    }
    albedo *= tinted * v_scale.rgb;
    half alpha = texel.a;
    if ((has & VERTEX_COLOR) != 0u) albedo *= v_color.rgb;
    if ((has & ALPHA_MAP) != 0u) {
        const half4 a = texture(t_alpha, v_uv * numbers.y, eye[0].w);
        alpha = (has & ALPHA_RED) != 0u ? a.r : a.a;
    }
    const half whole = (has & ALPHA_MAP) != 0u ? 1.0 : alpha;
    alpha *= numbers.z * v_scale.a;
    // Dirt, by the vertex color's red and green (1: clean) and a noise about its edge. It dims what it is on, or (DIRT_OVER) lies on it.
    const half weight = v_weight.x;
    half clean = weight, covered = 0.0;
    half2 kept = vec2(1.0); // of the reflectance and the gloss
    if ((has & NOISE) != 0u) clean = clamp((texture(t_noise, v_uv * dirt.y, eye[0].w).r * 2.0 - 1.0) * v_weight.y * shade.w + weight, 0.0, 1.0);
    if ((has & NOISE_CUTS) != 0u) alpha *= clean;
    if ((has & DECAL_CUTS) != 0u && whole * dirt.z * v_scale.a * ((has & NOISE_CUTS) != 0u ? clean : 1.0) < 0.5) alpha = 0.0; // (before a picture of its own, and how opaque it is)
    if ((has & VERTEX_ALPHA) != 0u) alpha *= v_color.a;
    if ((has & SHADE_MAP) != 0u) { // clothes: where little light gets in their folds, and where they are worn
        const half open = texture(t_alpha, v_uv * numbers.y, eye[0].w).r;
        albedo *= mix(shade.rgb, vec3(1.0), open * open);
    }
    if ((has & WORN) != 0u) {
        const half4 wear = texture(t_specular, v_uv * shine.y, eye[0].w);
        albedo *= mix(vec3(1.0), wear.rgb * wear.rgb * glass.rgb, wear.a);
    }
    const half3 lightless = (has & SHADED) != 0u ? mix(shade.rgb, vec3(1.0), v_color.b) : vec3(1.0);
    albedo *= lightless;
    if ((has & DIRT) != 0u) {
        half4 d = texture(t_dirt, v_uv * dirt.x, eye[0].w);
        d.rgb *= d.rgb;
        if ((has & DIRT_OVER) != 0u) {
            covered = (1.0 - clean) * (1.0 - weight) * d.a * dirt.z;
            albedo = mix(albedo, d.rgb * (1.0 + dirt.w * (lightless - 1.0)), covered);
            const half left = 1.0 - covered;
            kept = vec2(left * left * left, 1.0 - 0.3 * covered);
            if ((has & GLASS) != 0u) alpha = mix(alpha, 1.0, covered);
        } else {
            d.rgb = mix(d.rgb, vec3(1.0), clean * weight);
            albedo *= d.rgb;
            kept.x = pow(max(d.g, 1e-4), dirt.z);
        }
    }
#ifdef HAIR
    // The game draws all but the clearest of it, and softens that along the strands afterwards. Here the thinner it is, the fewer of a pixel's frames have it, and the frames are added up
    // (temporal.frag); where they are not, its edge is hard. (All of it down to a third: spread wider, what is behind it came through as grain.)
    const float grain = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy) + 5.588238 * button.w, vec2(0.06711056, 0.00583715))));
    if (alpha <= (button.w > 0.0 ? 0.0267 + 0.3 * grain : 0.18)) discard;
#elif defined(CUTOUT)
    if (alpha < 0.5) discard;
#endif
    const vec3 to_eye = normalize(eye_at - v_pos);
    const vec3 flat_n = unit(v_normal);
    vec3 n = flat_n;
    if ((has & NORMAL) != 0u) {
        const vec3 t = unit(v_tangent.xyz);
        const vec3 b = cross(t, n) * v_tangent.w;
#ifdef HAIR
        const half2 xy = (texture(t_normal, v_uv * numbers.x, eye[0].w).rg * 2.0 - 1.0) * dirt.y;
#else
        const half2 xy = texture(t_normal, v_uv * numbers.x, eye[0].w).rg * 2.0 - 1.0;
#endif
        n = unit(t * xy.x + b * xy.y + n * sqrt(max(1.0 - dot(xy, xy), 0.0)));
    }
    if (dot(flat_n, to_eye) < 0.0) n = -n; // (a double sided surface's back)

    // Specular: red the reflectance, green the gloss, blue (METAL_MASK) how much it is metal.
    const half3 s = (has & WORN) != 0u ? vec3(1.0) : texture(t_specular, v_uv * shine.y, eye[0].w).rgb;
    const half reflectance = clamp(s.r * shine.x, 0.0, 1.0) * kept.x, gloss = min(s.g * shine.z, 0.996) * kept.y;
    const half metal = (has & METAL_MASK) != 0u ? s.b : (has & DIELECTRIC) != 0u ? 0.0 : 1.0;
    // How much is mirrored, by the game's table (its fresnel_lut, met to about 0.02): a plastic only a tenth of its
    // reflectance or less but for its edges, a metal all of it.
    const half aslant = 1.0 - clamp(dot(n, to_eye), 0.0, 1.0), aslant4 = fourth(aslant);
    const half of_plastic = reflectance * (0.04 + 0.064 * gloss) + (0.2 + 0.4 * gloss * gloss * gloss) * aslant4 * shine.w;
    const half of_metal = reflectance + 0.49 * (1.0 - reflectance) * aslant4 * aslant * shine.w;
    const half mirror = clamp(mix(of_plastic, of_metal, metal), 0.0, 1.0) * lightless.g;
    if ((has & FUZZ) != 0u) { // cloth is brighter seen aslant, and some of it from straight ahead (dirt.w below 0)
        const half much = abs(dirt.w) * ((has & METAL_MASK) == 0u ? s.b : 1.0), c = clamp(abs(dot(n, to_eye)), 0.0, 1.0);
        const half ahead = dirt.w < 0.0 ? 1.0 - smoothstep(0.0, 0.3, 1.0 - c) : 0.0;
        albedo = min(albedo * (1.0 + much * kept.x * (2.0 * smoothstep(0.0, 0.6 - 0.3 * much, 0.6 - c) + ahead)), vec3(1.0));
    }
    if ((has & DOMED) != 0u) albedo *= 0.84 + 0.28 * n.y; // (the game's small cube for it: a little more from above, less from below)
    const half3 hue = albedo / max(max(albedo.r, albedo.g), max(albedo.b, 1e-4));
    if ((has & COATED) != 0u) { // a gloss over the color: seen aslant, light has come further through it
        const half c = dot(n, to_eye);
        albedo = pow(max(albedo, vec3(1e-4)), vec3(0.5 + 0.5 * inversesqrt(1.0 - 0.444444 * clamp(1.0 - c * c, 0.0, 1.0))));
    }
    half3 diffuse = mix(albedo * (1.0 - mirror), hue * 0.03125, fourth(metal));
    const half3 reflected = mix(vec3(1.0), hue, metal) * mirror;

    half3 lit, gleam = vec3(0.0);
#ifdef HAIR
    Strand hair;
    {
        const vec3 t = unit(v_tangent.xyz);
        const vec2 flow = texture(t_alpha, v_uv, eye[0].w).rg * 2.0 - 1.0;
        const vec3 way = t * flow.x + cross(t, flat_n) * (v_tangent.w * flow.y);
        hair.along = unit(way - n * dot(way, n));
    }
    const float seen = dot(to_eye, hair.along);
    hair.across = unit(to_eye - hair.along * seen), hair.eye = angle_of(seen);
    hair.hue = hue, hair.dark = log2(max(albedo * 0.5, vec3(1e-5))), hair.shine = clamp(s.r * shine.x, 0.0, 1.0);
    // The light that goes round falls on it from twelve ways in the game. Their sum, met to a tenth: of what comes from one way (but for how far the hair faces that), about 0.8 of it if it is from everywhere.
    const half3 about = exp2(hair.dark * 1.24) * (0.66 + 0.0254 * hair.dark) + (0.0043 + 0.058 * hue) * (hair.shine * sqrt(max(1.0 - squared(seen), 0.0)));
#endif
    if (round.x > 0.0 && v_lightmap.x >= 0.0) { // as the game has it: as if from one way, softer the more ways it comes from
        const half3 around = textureLod(t_bounce, v_lightmap, 0.0).rgb * round.x;
        const half4 way = textureLod(t_way, v_lightmap, 0.0);
        const half3 w = unit(way.xyz);
        const half n_w = dot(n, w), facing = clamp(n_w, 0.0, 1.0);
#ifdef HAIR
        lit = (around * mix(squared(0.5 + 0.5 * n_w), way.w < 0.0 ? 0.28 : 0.4 * n_w + 0.77, abs(way.w)) + round.y * 1.28) * about;
#else
        lit = around * mix(facing, way.w < 0.0 ? 0.216 : 0.4 * n_w + 0.6, abs(way.w)) + round.y; // (below 0: a thing's, bounce_things.comp)
        gleam = shine_of(around, lobe(dot(n, unit(vec3(w) + to_eye)), 0.85 * gloss) * facing * facing + 0.12);
#endif
    } else lit = vec3(look.y) * (0.75 + 0.25 * n.y);
#ifdef HAIR
    if (round.x <= 0.0 || v_lightmap.x < 0.0) lit *= about * 1.28;
#endif
    const ivec3 cell = ivec3(floor((v_pos - grid_origin.xyz) / grid_origin.w));
    if (look.w < 0.5 && all(greaterThanEqual(cell, ivec3(0))) && all(lessThan(cell, grid_size.xyz))) {
        const uvec2 list = cells[cell.x + grid_size.x * (cell.y + grid_size.y * cell.z)];
        for (uint i = 0u; i < list.y; ++i) {
            const uvec4 entry = lists[list.x + i]; // (one after another in memory: most of a cell's lights are turned away here)
            const vec3 off = uintBitsToFloat(entry.xyz) - v_pos;
            const float ball = unpackHalf2x16(entry.w).x;
            if (dot(off, off) >= ball * ball) continue;
            const uint id = entry.w >> 16;
            const vec3 way = lights[id].place.xyz - v_pos;
            // (Each number is read when it is wanted, what turns a light away first: most lights here miss the pixel.)
            const half4 direction = lights[id].direction, shape = lights[id].shape;
            const half gloss_here = gloss * shape.w;
            if (direction.w < 1.5) { // a strip
                if (STRIPS == 0u) continue; // (none reaches what is drawn so)
                // (Nearly all in half precision: its registers were the most the whole shader needed.)
                const half3 a = direction.xyz;
                const half along = dot(way, vec3(a)), half_length = shape.x;
                const half3 out_way = way - vec3(a) * along;
                const half away = max(length(out_way), 1e-2);
                const half2 more = lights[id].more.xy;
                const half beside = along - clamp(along, -half_length, half_length), d = sqrt(beside * beside + away * away);
                if (d >= more.y) continue;
                const half3 q = out_way / away;
                const half n_q = dot(n, q), n_a = dot(n, a);
                // The part of it above the surface.
                const half crossing = abs(n_a) > 1e-3 ? clamp(-(n_a * along + n_q * away) / n_a, -half_length, half_length) : 0.0;
                const half from = n_a > 1e-3 ? crossing : -half_length, to = n_a < -1e-3 ? crossing : half_length;
                if (from >= to) continue;
                const half s1 = along + from, s2 = along + to;
                const half facing = max(n_q * (angle_to(s2, away) - angle_to(s1, away)) + n_a * 0.5 * log2((s2 * s2 + away * away) / max(s1 * s1 + away * away, 0.001)), 0.0);
                const vec4 color = lights[id].color;
                half3 light = min(color.rgb * (fall_off(d, color.w, more) * facing), vec3(5000.0));
                if (INSIDE != 0u) light *= let_in(way);
#ifdef HAIR
                { // from its nearest, as much as comes from what of it is above the hair (clamped as below)
                    const vec3 line = direction.xyz;
                    const float best = from + clamp((-dot(way, line) - from) / (to - from), 0.0, 1.0) * (to - from);
                    const vec3 w = unit(way + line * best);
                    const half n_l = dot(n, w);
                    lit += min(color.rgb * (fall_off(d, color.w, more) * max(angle_to(s2, away) - angle_to(s1, away), 0.0)), vec3(5000.0)) * (through(hair, n_l) + along_strand(hair, w, n_l));
                    continue;
                }
#endif
                lit += light;
                if (shape.w > 0.0) {
                    // (In full: on polished glass half precision drew it as bands.)
                    // (`best` is clamped as a part of the strip: with its ends as they are, NVIDIA's compiler gives up on all of the shader.)
                    const vec3 r = reflect(-to_eye, n), line = direction.xyz;
                    const float a_r = dot(line, r);
                    const float best = from + clamp(((dot(way, r) * a_r - dot(way, line)) / max(1.0 - a_r * a_r, 1e-3) - from) / (to - from), 0.0, 1.0) * (to - from);
                    const vec3 w = unit(way + line * best);
                    gleam += shine_of(light, lobe(dot(n, normalize(w + to_eye)), gloss_here) * max(dot(n, w), 0.0));
                }
                continue;
            }
            const float d = length(way);
            const half3 w = way / max(d, 1e-4);
            const half n_l = dot(n, w);
            if (n_l <= 0.0 && shape.z <= 0.0) continue; // (turned away, and lets no light through)
            const vec4 more = lights[id].more;
            if (d >= more.y) continue;
            const vec4 from = lights[id].color;
            half3 beam = vec3(1.0);
            half cone = 1.0;
            if (direction.w > 2.5) {
                const vec4 up4 = lights[id].up;
                const vec3 up_ = up4.xyz;
                const float begin = up4.w;
                const float ahead = -dot(way, direction.xyz);
                if (ahead <= begin) continue;
                if (direction.w < 3.5) {
                    cone = smoothstep(0.0, 1.0, (ahead / max(d, 1e-4) - shape.x) / max(shape.y - shape.x, 1e-4));
                    if (cone <= 0.0) continue;
                }
                const vec4 across = lights[id].across;
                if (direction.w > 3.5 || across.w > 0.5) {
                    const vec2 at = vec2(-dot(way, across.xyz), dot(way, up_)) / ahead;
                    if (max(abs(at.x), abs(at.y)) >= 1.0) continue;
                    if (across.w > 0.5) {
                        const float number = floor(across.w) - 1.0;
                        const half3 g = textureLod(t_gobos, (vec2(mod(number, 8.0), floor(number / 8.0)) + clamp(at * 0.5 + 0.5, 0.5 / 128.0, 1.0 - 0.5 / 128.0)) / 8.0, 0.0).rgb;
                        beam = g * g;
                    }
                }
                if (more.z != 0.0) {
                    const half open = shadow_of(shadow_at(way, flat_n * (dot(flat_n, way) < 0.0 ? -more.w * ahead : more.w * ahead), across.xyz, up_, direction.xyz, begin, lights[id].place.w), more.z);
                    if (open <= 0.0) continue;
                    cone *= open;
                }
            }
            if (INSIDE != 0u) cone *= let_in(w);
            const half3 color = min(from.rgb * (fall_off(d, from.w, more.xy) * cone), vec3(5000.0)) * beam;
#ifdef HAIR
            lit += color * (through(hair, n_l) + along_strand(hair, w, n_l));
            continue;
#endif
            half facing = clamp(n_l, 0.0, 1.0);
            if (shape.z > 0.0) { // light through a little
                const float k = clamp((n_l + 0.25 * shape.z) / (1.0 + 0.25 * shape.z), 1e-3, 1.0);
                facing = k * exp(shape.z * (1.0 - 1.0 / k));
            }
            lit += color * facing;
            if (shape.w > 0.0 && n_l > 0.0) gleam += shine_of(color, n_l * lobe(dot(n, normalize(vec3(w) + to_eye)), gloss_here));
        }
    }
    // The room in it, from the cube taken there. As the game has it this is a part of the surface's own color: it is lit, or
    // dark, with the room (and hardly ever light by itself).
    half3 room = vec3(0.0), glow = vec3(0.0);
    const int glows = (v_room.x + 32768) >> 16; // 1: to be used, 2: to be taken, 3: to be pressed with a finger, 4: to be taken, and shows it from afar, 5: to be taken, and goes into her pockets, 6: such a one at rest, 7: such a one in the hand that tells where it goes
    if ((has & MIRRORS) != 0u && grid_size.w > 0) {
        const int room_of = v_room.x - (glows << 16);
        const uint id = room_of >= 0 ? uint(room_of) : flags.y;
        vec3 way = reflect(-to_eye, n) + 1e-5; // (no part of it 0)
        const vec4 taken = rooms[id].at;
        if (grid_size.w > 1 && taken.w > 0.5) { // where it meets the walls, seen from where the cube was taken
            const vec3 low = rooms[id].low.xyz, high = rooms[id].high.xyz, from = clamp(v_pos, low, high);
            const vec3 far = max((high - from) * sign(way), (low - from) * sign(way)) / max(abs(way), vec3(1e-4));
            way = from + way * min(far.x, min(far.y, far.z)) - taken.xyz;
        }
        const half4 color = rooms[id].color;
        const half3 seen = textureLod(t_cubes, vec4(way, float(id)), log2(0.765625 - 0.75 * gloss) + 5.66667).rgb;
        room = min(seen * seen * reflected * color.rgb * uintBitsToFloat(flags.w), vec3(2.0));
        glow = room * color.a * uintBitsToFloat(flags.z);
    }
    if ((has & (GLASS | BLENDED)) != (GLASS | BLENDED)) diffuse += room;
    lit = min(lit, vec3(20000.0)), gleam = min(gleam, vec3(20000.0)); // (times the exposure they still have to fit)
    half cover = 1.0;
    if ((has & GLASS) != 0u && (has & BLENDED) != 0u) {
        // A pane: what comes through it is tinted and dimmed, dirt covers it. (Its color comes ready for its cover.)
        const half n_v = clamp(dot(n, to_eye), 0.0, 1.0);
        const half3 straight = pow(max(glass.rgb, vec3(0.001)), vec3(glass.w)), through = pow(straight, vec3(1.0 / (n_v * n_v * 0.255 + 0.745)));
        diffuse += through * ((1.0 - alpha) * (1.0 - brightness(straight)) * (1.0 - mirror) * numbers.w);
        cover = min(mix(1.0 - brightness(through) * (1.0 - mirror), 1.0, alpha) + brightness(room), 1.0);
        diffuse += room;
    } else if ((has & BLENDED) != 0u) {
        cover = clamp(alpha, 0.0, 1.0);
        diffuse *= cover;
        gleam *= cover;
        glow *= cover;
    }
#ifdef HAIR
    half3 color = lit * look.x; // (its own color is in it)
#else
    half3 color = (diffuse * lit + reflected * gleam + glow) * look.x;
#endif
    if ((has & EMISSIVE) != 0u) color += diffuse * emits * (alpha * 8.0 * look.x); // (8: the game's, over all that glows)
    if (glows == 2) color += vec3(0.05, 0.36, 1.0) * (round.w * cover); // (the same over all of it, as the game's selection_overlay)
    else if (glows == 5) color += vec3(0.5, 0.09, 1.0) * (max(round.w, button.z) * cover);
    else if (glows == 6) color += vec3(0.5, 0.09, 1.0) * (button.z * cover * (1.0 - smoothstep(4.0, 7.5, distance(v_pos, eye_at))));
    else if (glows == 7) color += vec3(0.5, 0.09, 1.0) * (button.z * cover * 0.16); // (in the hand, and still to be seen for what it is)
    else if (glows == 1 && (has & BLENDED) == 0u) color += vec3(1.0, 0.32, 0.04) * round.w;
    else if (glows == 4) { // (a spot is as bright on a door's pane as on its frame)
        const half off = cue.w > 0.0 ? 1.0 - smoothstep(0.6, 1.0, length(v_pos - cue.xyz) / cue.w) : 1.0;
        color += vec3(0.05, 0.36, 1.0) * (button.y * off * (cue.w > 0.0 ? 1.0 : cover));
    }
    else if (glows == 3) { // (squared: its pulse is seen as even; a red button's own red is held back meanwhile, or the two would be orange)
        color.r = mix(color.r, min(color.r, color.g), min(button.x * 1.5, 1.0));
        color += vec3(0.02, 0.5, 0.075) * button.x * button.x;
    }
    if (look.w > 0.5) color = albedo * cover;
    else {
        const half past = (has & (EMISSIVE | BLENDED)) == EMISSIVE && eye[1].w > 0.5 ? brightness(color) * (1.0 / BEYOND_WHITE) : 0.0;
        color = toned(color);
        if (past > 1.0) color *= mix(1.0, (1.0 + BEYOND * log2(min(past, 64.0))) / max(max(color.r, color.g), max(color.b, 1e-3)), smoothstep(1.0, 1.5, past)); // (tone.glsl)
    }
    if (look.z < 0.5) color = pow(clamp(color, 0.0, 1.0), vec3(1.0 / 2.2));
    o_color = vec4(color, eye[1].w > 0.5 && (has & BLENDED) == 0u ? gl_FragCoord.z : cover);
}
