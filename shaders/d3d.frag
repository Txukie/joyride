#version 450
// joyride - Direct3D's pixels on the GPU: the software renderer's shade()
// (pcrecomp's d3d_raster.c), as its Metal counterpart (d3d_metal.m) has it:
// stage 0's colour and alpha operations, the colour key, the alpha test,
// specular and fog; the texture read texel by texel as d3d_raster.c reads it
// (nearest, or bilinear with keyed texels as transparent black), wrapping or
// clamping. Blending is the pipeline's.
//
// a: tex, colorkey, bilinear, wrap_u   b: wrap_v, colorop, colorarg1, colorarg2
// c: alphaop, alphaarg1, alphaarg2, alphatest   d: alphafunc, specular, fog, clear
// fogc.w: alpharef (0..255)

layout(location = 0) in vec4 dif;
layout(location = 1) in vec4 spec;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec4 col;

layout(set = 2, binding = 0) uniform sampler2D tx;     // the texture, BGRA as its ARGB cache
layout(set = 2, binding = 1) uniform usampler2D kt;    // 1 where a texel is the colour key
layout(set = 3, binding = 0) uniform U { ivec4 a; ivec4 b; ivec4 c; ivec4 d; vec4 tf; vec4 fogc; };

bool cmpf(int f, float x, float y) {
    switch (f) {
    case 1: return false; case 2: return x < y; case 3: return x == y; case 4: return x <= y;
    case 5: return x > y; case 6: return x != y; case 7: return x >= y; default: return true;
    }
}
vec4 arg(int s, vec4 tex, vec4 d, vec4 t) {
    vec4 o = (s & 0xF) == 2 ? tex : (s & 0xF) == 3 ? t : d;
    if ((s & 0x20) != 0) o = vec4(o.w);
    if ((s & 0x10) != 0) o = 1.0 - o;
    return o;
}
vec4 op(int o, vec4 x, vec4 y) {
    switch (o) {
    case 2: return x; case 3: return y; case 4: return x * y;
    case 5: return min(x * y * 2.0, vec4(1.0)); case 6: return min(x * y * 4.0, vec4(1.0));
    case 7: return min(x + y, vec4(1.0)); case 8: return clamp(x + y - 0.5, vec4(0.0), vec4(1.0));
    case 10: return max(x - y, vec4(0.0)); case 11: return min(x + y - x * y, vec4(1.0));
    default: return y;
    }
}
int wrapi(int i, int n, bool w) { if (w) { i = i % n; return i < 0 ? i + n : i; } return clamp(i, 0, n - 1); }

void main() {
    if (d.w != 0) { col = dif; return; }                  // a clear
    vec4 tex = vec4(1.0);
    bool has = a.x != 0, ck = a.y != 0;
    if (has) {
        ivec2 sz = textureSize(tx, 0);
        int w = sz.x, h = sz.y;
        bool wu = a.w != 0, wv = b.x != 0;
        if (a.z == 0) {
            ivec2 p = ivec2(wrapi(int(floor(uv.x * float(w))), w, wu), wrapi(int(floor(uv.y * float(h))), h, wv));
            tex = texelFetch(tx, p, 0);
            if (ck && texelFetch(kt, p, 0).x != 0u) discard;
        } else {
            float x = uv.x * float(w) - 0.5, y = uv.y * float(h) - 0.5;
            float x0 = floor(x), y0 = floor(y), fx = x - x0, fy = y - y0;
            int xs0 = wrapi(int(x0), w, wu), xs1 = wrapi(int(x0) + 1, w, wu);
            int ys0 = wrapi(int(y0), h, wv), ys1 = wrapi(int(y0) + 1, h, wv);
            ivec2 ps[4] = ivec2[4](ivec2(xs0, ys0), ivec2(xs1, ys0), ivec2(xs0, ys1), ivec2(xs1, ys1));
            float wt[4] = float[4]((1.0 - fx) * (1.0 - fy), fx * (1.0 - fy), (1.0 - fx) * fy, fx * fy);
            vec4 acc = vec4(0.0);
            float kw = 0.0;
            for (int k = 0; k < 4; k++) {
                if (ck && texelFetch(kt, ps[k], 0).x != 0u) { kw += wt[k]; continue; }
                acc += texelFetch(tx, ps[k], 0) * wt[k];
            }
            if (ck && kw > 0.5) discard;
            tex = acc;
        }
    }
    col.rgb = has && b.y != 1 ? op(b.y, arg(b.z, tex, dif, tf), arg(b.w, tex, dif, tf)).rgb : dif.rgb;
    col.a = has && c.x != 1 ? op(c.x, arg(c.y, tex, dif, tf), arg(c.z, tex, dif, tf)).a : dif.a;
    if (c.w != 0 && !cmpf(d.x, col.a * 255.0, fogc.w)) discard;
    if (d.y != 0) col.rgb = min(col.rgb + spec.rgb, vec3(1.0));
    if (d.z != 0) { float f = clamp(spec.w, 0.0, 1.0); col.rgb = col.rgb * f + fogc.rgb * (1.0 - f); }
}
