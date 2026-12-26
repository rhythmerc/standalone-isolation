#version 450
// How bright the frame is at a grid of points (render/meter.h). Of the left eye's.
layout(location = 0) flat in int v_layer;
layout(location = 1) in vec2 v_ndc;
layout(set = 2, binding = 0) uniform mediump sampler2DArray u_color;
layout(set = 3, binding = 0) uniform Where { vec4 where; }; // in it: top left, size
layout(location = 0) out mediump float o_bright;
void main() { o_bright = dot(textureLod(u_color, vec3(where.xy + (v_ndc * 0.5 + 0.5) * where.zw, 0.0), 0.0).rgb, vec3(0.299, 0.587, 0.114)); }
