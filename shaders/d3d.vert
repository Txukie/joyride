#version 450
// joyride - Direct3D's triangles on the GPU (src/hle/d3d_sdlgpu.c): screen
// space vertices as d3d.c hands them over (rvert_t), positioned on the
// surface by its own size whatever size its GPU texture is, so the same
// triangles draw at any resolution. w = 1/rhw: perspective-correct, as the
// software renderer interpolates.

struct V {
    vec4 p;         // x, y (surface pixels), z, rhw
    vec4 dif;       // diffuse, 0..1
    vec4 spec;      // specular rgb, fog factor
    vec4 uv;        // u, v, -, -
};
layout(std430, set = 0, binding = 0) readonly buffer Verts { V v[]; };
layout(set = 1, binding = 0) uniform Size { vec4 size; };   // the surface's width, height

layout(location = 0) out vec4 dif;
layout(location = 1) out vec4 spec;
layout(location = 2) out vec2 uv;

void main() {
    V g = v[gl_VertexIndex];
    float rhw = g.p.w;
    float w = rhw > 0.0 && !isinf(rhw) && !isnan(rhw) ? 1.0 / rhw : 1.0;
    float nx = g.p.x / size.x * 2.0 - 1.0, ny = 1.0 - g.p.y / size.y * 2.0;
    float z = clamp(g.p.z, 0.0, 1.0);
    gl_Position = vec4(nx * w, ny * w, z * w, w);
    dif = g.dif;
    spec = g.spec;
    uv = g.uv.xy;
}
