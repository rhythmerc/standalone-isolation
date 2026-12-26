// Light, times the exposure, as the display is to have it (render/grade.h): one look into a small table.
// (TONE: in what precision. The surfaces have no light so strong or so faint that half of it would not do; the effects have.)
#ifndef TONE
#define TONE mediump
#endif
TONE vec3 toned(TONE vec3 x) {
    x = min(x, vec3(20.0));
    const TONE vec3 s = textureLod(t_grade, sqrt(x / (x + 1.0)) * (31.0 / 32.0 / 0.9759001) + 0.5 / 32.0, 0.0).rgb;
    return s * s;
}
// What glows brighter than white keeps by how much, as a little over 1: smoke is laid over the picture once it is toned, and a lamp
// that is ten times white is still white behind it (LevelRenderer::draw_over; temporal.frag, ADDED). In the game smoke lies on the light itself.
const mediump float BEYOND = 0.06, BEYOND_WHITE = 4.0; // for each doubling; the light that comes out as about white
