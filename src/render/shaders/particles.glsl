// What the two particle shaders are told of a system (level_renderer.h's Blown), and what goes from one to the other.
#define PARTICLES(where) \
layout(where, binding = 0) uniform System { \
    vec4 row0, row1, row2;  /* the emitter: the world's x, y and z rows */ \
    vec4 time;     /* seconds since it began, and from then to its end; its random number; the flow's clock */ \
    vec4 life;     /* a particle's, least and most; its brightness, as it begins and as it ends */ \
    vec4 size;     /* least and most as it begins, and as it ends */ \
    vec4 shape;    /* width over height, how far off it is out of sight (m), the parts of its life in which it comes and goes */ \
    vec4 area;     /* where they begin, over the emitter's axes; how: 0 in a disc, 1 on its rim, 2 in a ball, 3 on it, 4 in a box */ \
    vec4 launch;   /* m/s, least and most, how fast that is lost; 1: they are thrown; 2: at speeds that change, m/s, by `speeds` */ \
    vec4 fall;     /* half of what they are pulled down by, least and most; how wide they are thrown, 0 to 1 */ \
    vec4 turn;     /* how fast they turn: least and most, and what of it is lost: that, more or less by */ \
    vec4 near;     /* how fast it is lost; from where to where they fade before the eye (m; 0: they do not); 1: turned at random */ \
    vec4 frames;   /* the picture's: how many, in how many rows, how often through; where in it the particle is, up */ \
    vec4 wind; \
    vec4 middle;   /* between the eyes; how much of the light it gets */ \
    vec4 across, upward; /* of what faces the eyes; w: the first how it lies: 0 along its way and as long as it is fast, 1 as these two say, 2 flat on the emitter's plane, 3 along its way; the second 1: turned over left to right, 2: also top to bottom */ \
    vec4 grid_origin; /* level.frag's */ \
    ivec4 grid_size; \
    vec4 look;     /* exposure, 1: the target encodes sRGB itself; how strong its picture is; 1: what of it is seen shrinks as it fades */ \
    vec4 tint;     /* its color; w: how much of what is behind it it hides (0: it only adds its light) */ \
    vec4 more;     /* 1: lamps light it; how near to what is behind it it fades (m; 0: it does not); 1: each has one picture of the many and keeps it; over how far (m) it fades again beyond that (0: it does not) */ \
    vec4 around;   /* where in the picture of the light that goes round its own is, below 0: nowhere; z: the share of them that is drawn, each the stronger for it; w: how much of that light */ \
    vec4 flow;     /* seconds to go round, how fast, the picture's scale, how far; first 0: none */ \
    vec4 tint_mid; /* its color at.. ; w: 1: it is not seen from ahead or behind */ \
    vec4 tint_end; /* and as it ends; w: ..this part of its life (0: no middle one) */ \
    vec4 speeds;   /* m/s, least and most: at half its life, and as it ends */ \
    vec4 sway;     /* how far beside its place it is, least and most (of its size); how often it sways in its life, least and most */ \
    vec4 swing;    /* how far, least and most; where in the picture the particle is, across; 1: they begin at once and only once, 2: they are thrown out from where they begin, 3: both */ \
    vec4 bounds;   /* of the picture's strength, what is seen: from, as the time below begins and as it ends; and to, likewise */ \
    vec4 ramp;     /* 1: the picture's strength picks its color from another, 2: how solid it is too; that time (s; 0: all is seen); one over how soft these bounds are; how fast the color goes on down the picture (0: it does not) */ \
    vec4 far;      /* where from it is seen against the sky; w: 1: it is */ \
    vec4 kind;     /* over 0: only what is more solid than this is seen, and that wholly; 1: its picture is as strong as it is to be already; 1: the lamps' shadows fall in it; the time (since it began) from which none begins: those there are end by themselves (0: it goes on) */ \
}
