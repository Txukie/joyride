#version 450
// joyride - joyride's settings (F1, overlay.c) over a picture drawn on the
// GPU (GTA2's): drawn by SDL's software renderer onto a transparent layer
// at the game's size, so its colours are already multiplied by its alpha;
// blended ONE, ONE_MINUS_SRC_ALPHA by the pipeline.

layout(set = 2, binding = 0) uniform sampler2D layer;
layout(set = 3, binding = 0) uniform Params { vec4 prm; };   // scale (picture pixels a layer pixel)

layout(location = 0) out vec4 o;

void main() {
    o = texelFetch(layer, ivec2(gl_FragCoord.xy / prm.x), 0);
}
