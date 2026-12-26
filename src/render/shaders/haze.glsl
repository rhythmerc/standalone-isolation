// What the shaders of the haze are told (src/render/haze.cpp): balls of fog, and beams of light in dusty air.
const int MOST = 64; // of one kind at a time (kMostAtOnce)
#define VIEWS layout(set = 1, binding = 1) uniform Views { mat4 view_proj[2]; vec4 eyes[2]; /* 0's w: the exposure */ }
#define FRAME layout(set = 3, binding = 0) uniform Frame { vec4 drawn, one; } /* where in it the frame was drawn: top left, size; one over the picture's size */
#define BEHIND(view) (1.0 / (textureLod(u_color, vec3(drawn.xy + gl_FragCoord.xy * one.xy * drawn.zw, float(view)), 0.0).a * 19.9995 + 0.0005)) /* how far the frame is there, along the view: 0.05 m to 2000 */
