// What the two visor shaders are told (level_renderer.h's Visor).
#define VISOR(where) \
layout(where, binding = 0) uniform Glass { \
    vec4 row0, row1, row2;  /* the glass: the world's x, y and z rows */ \
    vec4 grid_origin; /* level.frag's */ \
    ivec4 grid_size; \
    vec4 around;   /* where its own is in the picture of the light that goes round; z: how often its drops go over it; w: how much of that light */ \
    vec4 look;     /* exposure, 1: the target encodes sRGB itself; how much of the light its dirt sends on; how often its small dirt goes over it */ \
}
