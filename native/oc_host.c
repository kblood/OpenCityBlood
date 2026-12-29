// oc_host: the small native layer under OpenCity Blood. A Win32 window, a Direct3D 11 renderer,
// keyboard and mouse, a 2D overlay with text, screenshots. Only system libraries are used.
// The game itself is Blood: this file knows nothing about cities, cars or people.
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <initguid.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dcompiler.h>
#include <wincodec.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAFE_RELEASE(x) do { if (x) { IUnknown_Release((IUnknown *)(x)); (x) = NULL; } } while (0)

// ---------------------------------------------------------------- types shared with Blood

typedef struct { float px, py, pz, nx, ny, nz; uint32_t color; float u, v; uint32_t mat; } Vertex;

enum { DRAW_BLEND = 1, DRAW_NO_SHADOW = 2, DRAW_NO_CULL = 4 };

typedef struct {
    ID3D11Buffer *vb, *ib;
    UINT nindex, vcap, icap;
    float centre[3], radius;
    int used, texture;
} Mesh;

typedef struct { uint32_t mesh; float model[16]; float tint[4]; int flags; float dist; } DrawCmd;
typedef struct { float x, y, u, v; uint32_t color; } Vert2;

typedef struct {
    float viewproj[16];
    float lightvp[16];
    float cam[4];       // xyz, time seconds
    float sun_dir[4];   // towards the sun
    float sun_col[4];
    float ambient[4];
    float sky_top[4];
    float horizon[4];   // w = fog density per metre
    float params[4];    // x = night 0..1, y = cloud cover 0..1, z = wetness, w = shadow texel
    float invvp[16];
    float light_pos[32][4];   // xyz, radius
    float light_col[32][4];
    float nlights[4];
} FrameCB;

typedef struct { float model[16]; float tint[4]; } ObjCB;

// ---------------------------------------------------------------- state

static HWND g_hwnd;
static int g_width = 1280, g_height = 720, g_open, g_vsync = 1, g_hidden;
static ID3D11Device *g_dev;
static ID3D11DeviceContext *g_ctx;
static IDXGISwapChain *g_swap;
static ID3D11RenderTargetView *g_rtv;
static ID3D11Texture2D *g_msaa, *g_depth, *g_shadow_tex;
static ID3D11RenderTargetView *g_msaa_rtv;
static ID3D11DepthStencilView *g_dsv, *g_shadow_dsv;
static ID3D11ShaderResourceView *g_shadow_srv, *g_font_srv;
static ID3D11VertexShader *g_vs, *g_vs_shadow, *g_vs_sky, *g_vs_2d;
static ID3D11PixelShader *g_ps, *g_ps_sky, *g_ps_2d;
static ID3D11InputLayout *g_il, *g_il_2d;
static ID3D11Buffer *g_cb_frame, *g_cb_obj, *g_vb_2d;
static ID3D11RasterizerState *g_rs, *g_rs_shadow, *g_rs_nocull;
static ID3D11DepthStencilState *g_ds, *g_ds_read, *g_ds_off;
static ID3D11BlendState *g_bs_alpha, *g_bs_none;
static ID3D11SamplerState *g_smp, *g_smp_shadow;
static UINT g_samples = 4;

static Mesh *g_meshes;
static int g_nmesh, g_capmesh;
static DrawCmd *g_draws;
static int g_ndraw, g_capdraw;
static Vert2 *g_v2;
static int g_nv2, g_capv2;
static FrameCB g_frame;
static float g_shadow_range = 120.0f;

static uint8_t g_key[256], g_key_edge[256], g_mouse[5], g_mouse_edge[5];
static int g_mx, g_my, g_dx, g_dy, g_wheel, g_captured, g_focus = 1;
static LARGE_INTEGER g_qpf, g_qpc0;

#define SHADOW_SIZE 2048
#define FONT_W 1024
#define FONT_H 512
#define FONT_PX 40
static struct { float u0, v0, u1, v1, adv; } g_glyph[256];
static float g_white_u, g_white_v;
#define TEXTURES 256
static ID3D11ShaderResourceView *g_tex[TEXTURES];
static int g_ntex;
static ID3D11SamplerState *g_smp_point;

// ---------------------------------------------------------------- matrices (row vectors, row-major)

static void mat_identity(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1.0f; }

static void mat_mul(float *out, const float *a, const float *b) {
    float r[16];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++)
            r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
    memcpy(out, r, 64);
}

static void v3_norm(float *v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-8f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void v3_cross(float *o, const float *a, const float *b) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static float v3_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

// Right-handed look-at, y up.
static void mat_lookat(float *m, const float *eye, const float *at) {
    float z[3] = { eye[0] - at[0], eye[1] - at[1], eye[2] - at[2] };
    float up[3] = { 0, 1, 0 }, x[3], y[3];
    v3_norm(z);
    if (fabsf(z[1]) > 0.999f) { up[1] = 0; up[2] = 1; }
    v3_cross(x, up, z); v3_norm(x);
    v3_cross(y, z, x);
    mat_identity(m);
    m[0] = x[0]; m[1] = y[0]; m[2] = z[0];
    m[4] = x[1]; m[5] = y[1]; m[6] = z[1];
    m[8] = x[2]; m[9] = y[2]; m[10] = z[2];
    m[12] = -v3_dot(x, eye); m[13] = -v3_dot(y, eye); m[14] = -v3_dot(z, eye);
}

static void mat_perspective(float *m, float fovy, float aspect, float zn, float zf) {
    float h = 1.0f / tanf(fovy * 0.5f);
    memset(m, 0, 64);
    m[0] = h / aspect; m[5] = h;
    m[10] = zf / (zn - zf); m[11] = -1.0f;
    m[14] = zn * zf / (zn - zf);
}

static void mat_ortho(float *m, float half, float zn, float zf) {
    memset(m, 0, 64);
    m[0] = 1.0f / half; m[5] = 1.0f / half;
    m[10] = 1.0f / (zn - zf); m[14] = zn / (zn - zf); m[15] = 1.0f;
}

static int mat_invert(float *out, const float *m) {
    float inv[16];
    inv[0] = m[5]*m[10]*m[15]-m[5]*m[11]*m[14]-m[9]*m[6]*m[15]+m[9]*m[7]*m[14]+m[13]*m[6]*m[11]-m[13]*m[7]*m[10];
    inv[4] = -m[4]*m[10]*m[15]+m[4]*m[11]*m[14]+m[8]*m[6]*m[15]-m[8]*m[7]*m[14]-m[12]*m[6]*m[11]+m[12]*m[7]*m[10];
    inv[8] = m[4]*m[9]*m[15]-m[4]*m[11]*m[13]-m[8]*m[5]*m[15]+m[8]*m[7]*m[13]+m[12]*m[5]*m[11]-m[12]*m[7]*m[9];
    inv[12] = -m[4]*m[9]*m[14]+m[4]*m[10]*m[13]+m[8]*m[5]*m[14]-m[8]*m[6]*m[13]-m[12]*m[5]*m[10]+m[12]*m[6]*m[9];
    inv[1] = -m[1]*m[10]*m[15]+m[1]*m[11]*m[14]+m[9]*m[2]*m[15]-m[9]*m[3]*m[14]-m[13]*m[2]*m[11]+m[13]*m[3]*m[10];
    inv[5] = m[0]*m[10]*m[15]-m[0]*m[11]*m[14]-m[8]*m[2]*m[15]+m[8]*m[3]*m[14]+m[12]*m[2]*m[11]-m[12]*m[3]*m[10];
    inv[9] = -m[0]*m[9]*m[15]+m[0]*m[11]*m[13]+m[8]*m[1]*m[15]-m[8]*m[3]*m[13]-m[12]*m[1]*m[11]+m[12]*m[3]*m[9];
    inv[13] = m[0]*m[9]*m[14]-m[0]*m[10]*m[13]-m[8]*m[1]*m[14]+m[8]*m[2]*m[13]+m[12]*m[1]*m[10]-m[12]*m[2]*m[9];
    inv[2] = m[1]*m[6]*m[15]-m[1]*m[7]*m[14]-m[5]*m[2]*m[15]+m[5]*m[3]*m[14]+m[13]*m[2]*m[7]-m[13]*m[3]*m[6];
    inv[6] = -m[0]*m[6]*m[15]+m[0]*m[7]*m[14]+m[4]*m[2]*m[15]-m[4]*m[3]*m[14]-m[12]*m[2]*m[7]+m[12]*m[3]*m[6];
    inv[10] = m[0]*m[5]*m[15]-m[0]*m[7]*m[13]-m[4]*m[1]*m[15]+m[4]*m[3]*m[13]+m[12]*m[1]*m[7]-m[12]*m[3]*m[5];
    inv[14] = -m[0]*m[5]*m[14]+m[0]*m[6]*m[13]+m[4]*m[1]*m[14]-m[4]*m[2]*m[13]-m[12]*m[1]*m[6]+m[12]*m[2]*m[5];
    inv[3] = -m[1]*m[6]*m[11]+m[1]*m[7]*m[10]+m[5]*m[2]*m[11]-m[5]*m[3]*m[10]-m[9]*m[2]*m[7]+m[9]*m[3]*m[6];
    inv[7] = m[0]*m[6]*m[11]-m[0]*m[7]*m[10]-m[4]*m[2]*m[11]+m[4]*m[3]*m[10]+m[8]*m[2]*m[7]-m[8]*m[3]*m[6];
    inv[11] = -m[0]*m[5]*m[11]+m[0]*m[7]*m[9]+m[4]*m[1]*m[11]-m[4]*m[3]*m[9]-m[8]*m[1]*m[7]+m[8]*m[3]*m[5];
    inv[15] = m[0]*m[5]*m[10]-m[0]*m[6]*m[9]-m[4]*m[1]*m[10]+m[4]*m[2]*m[9]+m[8]*m[1]*m[6]-m[8]*m[2]*m[5];
    float det = m[0]*inv[0]+m[1]*inv[4]+m[2]*inv[8]+m[3]*inv[12];
    if (fabsf(det) < 1e-20f) return 0;
    for (int i = 0; i < 16; i++) out[i] = inv[i] / det;
    return 1;
}

// ---------------------------------------------------------------- shaders

static const char *HLSL =
"cbuffer Frame : register(b0) { row_major float4x4 viewproj; row_major float4x4 lightvp; float4 cam; float4 sun_dir; float4 sun_col; float4 ambient; float4 sky_top; float4 horizon; float4 params; row_major float4x4 invvp; float4 light_pos[32]; float4 light_col[32]; float4 nlights; };\n"
"cbuffer Obj : register(b1) { row_major float4x4 model; float4 tint; };\n"
"Texture2D shadow_map : register(t0); SamplerComparisonState shadow_smp : register(s0);\n"
"Texture2D font : register(t1); SamplerState smp : register(s1); Texture2D skin : register(t2); SamplerState smp_point : register(s2);\n"
"struct VIn { float3 p : POSITION; float3 n : NORMAL; float4 c : COLOR; float2 uv : TEXCOORD; uint mat : MATID; };\n"
"struct VOut { float4 pos : SV_Position; float3 wp : WPOS; float3 n : NORMAL; float4 c : COLOR; float2 uv : TEXCOORD; nointerpolation uint mat : MATID; };\n"
"VOut vs_main(VIn i) { VOut o; float4 w = mul(float4(i.p,1), model); o.wp = w.xyz; o.pos = mul(w, viewproj); o.n = mul(float4(i.n,0), model).xyz; o.c = i.c * tint; o.uv = i.uv; o.mat = i.mat; return o; }\n"
"float4 vs_shadow(VIn i) : SV_Position { float4 w = mul(float4(i.p,1), model); return mul(w, lightvp); }\n"
"float hash(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }\n"
"float noise(float2 p) { float2 i = floor(p), f = frac(p); f = f*f*(3-2*f); return lerp(lerp(hash(i), hash(i+float2(1,0)), f.x), lerp(hash(i+float2(0,1)), hash(i+float2(1,1)), f.x), f.y); }\n"
"float fbm(float2 p) { float a = 0.5, s = 0; for (int k = 0; k < 4; k++) { s += a * noise(p); p *= 2.03; a *= 0.5; } return s; }\n"
"float3 sky_colour(float3 d) {\n"
"  float h = saturate(d.y); float3 c = lerp(horizon.rgb, sky_top.rgb, pow(h, 0.55));\n"
"  float sd = saturate(dot(d, sun_dir.xyz)); c += sun_col.rgb * (pow(sd, 900) * 6 + pow(sd, 8) * 0.18) * (1 - params.x);\n"
"  if (d.y > 0.01) { float2 p = d.xz / (d.y + 0.08) * 1.3 + cam.w * 0.004; float cl = smoothstep(1.0 - params.y, 1.35 - params.y * 0.6, fbm(p * 1.4) * 1.4); float3 cc = lerp(horizon.rgb * 1.05, sun_col.rgb * 0.55 + ambient.rgb, 0.6); c = lerp(c, cc, cl * saturate(d.y * 5)); }\n"
"  if (params.x > 0.05 && d.y > 0) { float2 g = d.xz / (d.y + 0.2) * 160; float st = step(0.996, hash(floor(g))); c += st * params.x * 0.8 * saturate(d.y * 4); }\n"
"  return c; }\n"
"float shadow_at(float3 wp, float3 n) {\n"
"  float4 lp = mul(float4(wp + n * 0.08, 1), lightvp); float3 p = lp.xyz / lp.w; float2 uv = float2(p.x * 0.5 + 0.5, 0.5 - p.y * 0.5);\n"
"  if (any(uv < 0) || any(uv > 1) || p.z > 1) return 1;\n"
"  float s = 0; [unroll] for (int x = -1; x <= 1; x++) [unroll] for (int y = -1; y <= 1; y++) s += shadow_map.SampleCmpLevelZero(shadow_smp, uv + float2(x, y) * params.w, p.z - 0.0016);\n"
"  float edge = saturate((max(abs(p.x), abs(p.y)) - 0.85) / 0.15); return lerp(s / 9, 1, edge); }\n"
"float4 ps_main(VOut i, bool front : SV_IsFrontFace) : SV_Target {\n"
"  float3 n = normalize(i.n); float3 base = i.c.rgb; float alpha = i.c.a; float3 emit = 0; float spec = 0.0, gloss = 24;\n"
"  float3 v = cam.xyz - i.wp; float dist = length(v); v /= max(dist, 0.001); float fade = saturate(1 - dist / 180);\n"
"  uint m = i.mat;\n"
"  if (m == 11) {\n"
"    float4 tx = skin.Sample(smp_point, i.uv); uint a = (uint)(tx.a * 255 + 0.5); uint code = a >= 248 ? 255 : (a & 248);\n"
"    base = tx.rgb; alpha = 1; float3 r = reflect(-v, n); float fr = 0.04 + 0.35 * pow(1 - saturate(dot(n, v)), 4);\n"
"    if (code == 128) { base = i.c.rgb; spec = 0.6; gloss = 110; base = lerp(base, sky_colour(float3(r.x, abs(r.y), r.z)), fr); }\n"
"    else if (code == 64) { emit += base * params.x * 2.0; }\n"
"    else if (code == 32) { emit += base * params.x * 0.9; }\n"
"    else { if (tx.b > tx.r * 1.12 && tx.g > tx.r * 1.02 && tx.b < 0.65) { base = lerp(base, sky_colour(float3(r.x, abs(r.y), r.z)) * 0.7, 0.2 + fr); spec = 0.8; gloss = 160; } } }\n"
"  else if (m == 1) { float g = noise(i.wp.xz * 6) * 0.5 + noise(i.wp.xz * 0.35) * 0.5; base *= 0.85 + 0.3 * lerp(0.5, g, fade); spec = 0.05 + params.z * 0.6; gloss = 60; }\n"
"  else if (m == 2) {\n"
"    float2 cell = i.uv / float2(3.0, 3.2); float2 f = frac(cell), id = floor(cell);\n"
"    float2 aa = fwidth(cell) * 1.2;\n"
"    float wx = smoothstep(0.16 - aa.x, 0.16 + aa.x, f.x) * (1 - smoothstep(0.84 - aa.x, 0.84 + aa.x, f.x));\n"
"    float wy = smoothstep(0.28 - aa.y, 0.28 + aa.y, f.y) * (1 - smoothstep(0.82 - aa.y, 0.82 + aa.y, f.y));\n"
"    float win = wx * wy * step(abs(n.y), 0.5);\n"
"    float far = saturate((max(aa.x, aa.y) - 0.35) * 2); win = lerp(win, 0.36 * step(abs(n.y), 0.5), far);\n"
"    base *= 0.92 + 0.16 * noise(i.uv * 1.7);\n"
"    float3 r = reflect(-v, n); float3 glass = lerp(float3(0.05, 0.07, 0.10), sky_colour(float3(r.x, abs(r.y), r.z)) * 0.55, 0.25 + 0.5 * pow(1 - saturate(dot(n, v)), 3));\n"
"    base = lerp(base, glass, win);\n"
"    float lit = step(0.62, hash(id + floor(i.wp.xz * 0.11))) * params.x; emit += win * lit * float3(1.0, 0.78, 0.45) * 0.85; spec = win * 0.5; gloss = 90; }\n"
"  else if (m == 3) { return float4(base * (1.0 + params.x * 0.4), alpha); }\n"
"  else if (m == 4) { float g = fbm(i.wp.xz * 1.6); base *= 0.75 + 0.5 * lerp(0.5, g, fade * 0.8 + 0.2); }\n"
"  else if (m == 5) { float2 q = i.wp.xz / 0.9; float2 f = abs(frac(q) - 0.5); float joint = step(0.47, max(f.x, f.y)) * fade; base *= 0.93 + 0.14 * hash(floor(q)) * fade; base *= 1 - 0.22 * joint; spec = params.z * 0.3; }\n"
"  else if (m == 6) { float t = cam.w; float2 q = i.wp.xz; float nx = noise(q * 0.35 + t * 0.35) - 0.5 + (noise(q * 1.3 - t * 0.6) - 0.5) * 0.5; float nz = noise(q * 0.35 + 17 - t * 0.3) - 0.5 + (noise(q * 1.3 + 5 + t * 0.5) - 0.5) * 0.5; n = normalize(float3(nx * 0.35, 1, nz * 0.35)); float3 r = reflect(-v, n); float fr = 0.08 + 0.92 * pow(1 - saturate(dot(n, v)), 5); base = lerp(base * 0.6, sky_colour(float3(r.x, abs(r.y), r.z)), fr); spec = 0.9; gloss = 180; }\n"
"  else if (m == 7) { float3 r = reflect(-v, n); float fr = 0.06 + 0.5 * pow(1 - saturate(dot(n, v)), 4); base = lerp(base, sky_colour(float3(r.x, abs(r.y), r.z)), fr); spec = 0.7; gloss = 120; }\n"
"  else if (m == 8) { float3 r = reflect(-v, n); base = lerp(base * 0.35, sky_colour(float3(r.x, abs(r.y), r.z)) * 0.7, 0.2 + 0.6 * pow(1 - saturate(dot(n, v)), 3)); spec = 1.0; gloss = 200; }\n"
"  else if (m == 9) { base *= 0.7 + 0.6 * noise(i.wp.xz * 3 + i.wp.y * 3); }\n"
"  else if (m == 10) { emit += base * params.x * 1.6; }\n"
"  float ndl = saturate(dot(n, sun_dir.xyz)); float sh = (ndl > 0 && sun_col.r + sun_col.g > 0.02) ? shadow_at(i.wp, n) : 0;\n"
"  float3 amb = ambient.rgb * lerp(0.62, 1.12, n.y * 0.5 + 0.5);\n"
"  float3 lit = base * (amb + sun_col.rgb * ndl * sh);\n"
"  if (spec > 0) { float3 hv = normalize(sun_dir.xyz + v); lit += sun_col.rgb * pow(saturate(dot(n, hv)), gloss) * spec * sh; }\n"
"  for (int k = 0; k < (int)nlights.x; k++) { float3 d = light_pos[k].xyz - i.wp; float l = length(d); float a = saturate(1 - l / light_pos[k].w); if (a > 0) { float3 ld = d / max(l, 0.001); float nd = saturate(dot(n, ld)) * 0.85 + 0.15; lit += base * light_col[k].rgb * a * a * nd; if (spec > 0) lit += light_col[k].rgb * pow(saturate(dot(n, normalize(ld + v))), gloss) * spec * a * a; } }\n"
"  lit += emit;\n"
"  float fog = 1 - exp(-dist * horizon.w); float3 dir = -v; float3 fc = lerp(horizon.rgb, sky_top.rgb, 0.12) + sun_col.rgb * pow(saturate(dot(dir, sun_dir.xyz)), 8) * 0.12 * (1 - params.x); lit = lerp(lit, fc, saturate(fog));\n"
"  lit = lit / (1 + max(lit - 0.8, 0) * 0.6);\n"
"  return float4(lit, alpha); }\n"
"struct SOut { float4 pos : SV_Position; float2 ndc : TEXCOORD; };\n"
"SOut vs_sky(uint id : SV_VertexID) { SOut o; float2 p = float2((id << 1) & 2, id & 2); o.ndc = p * float2(2, -2) + float2(-1, 1); o.pos = float4(o.ndc, 1, 1); return o; }\n"
"float4 ps_sky(SOut i) : SV_Target { float4 f = mul(float4(i.ndc, 1, 1), invvp); float3 d = normalize(f.xyz / f.w - cam.xyz); float3 c = d.y >= 0 ? sky_colour(d) : lerp(horizon.rgb, horizon.rgb * 0.6, saturate(-d.y * 3)); return float4(c, 1); }\n"
"struct V2In { float2 p : POSITION; float2 uv : TEXCOORD; float4 c : COLOR; };\n"
"struct V2Out { float4 pos : SV_Position; float2 uv : TEXCOORD; float4 c : COLOR; };\n"
"V2Out vs_2d(V2In i) { V2Out o; o.pos = float4(i.p, 0, 1); o.uv = i.uv; o.c = i.c; return o; }\n"
"float4 ps_2d(V2Out i) : SV_Target { return float4(i.c.rgb, i.c.a * font.Sample(smp, i.uv).a); }\n";

static ID3DBlob *compile(const char *entry, const char *target) {
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = D3DCompile(HLSL, strlen(HLSL), "oc", NULL, NULL, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) {
        fprintf(stderr, "oc_host: shader %s: %s\n", entry, err ? (char *)ID3D10Blob_GetBufferPointer(err) : "?");
        return NULL;
    }
    if (err) ID3D10Blob_Release(err);
    return code;
}

// ---------------------------------------------------------------- font atlas (drawn by GDI at start)

static int make_font(void) {
    BITMAPINFO bi = { 0 };
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = FONT_W; bi.bmiHeader.biHeight = -FONT_H;
    bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    uint32_t *bits = NULL;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
    HFONT font = CreateFontA(-FONT_PX, 0, 0, 0, FW_SEMIBOLD, 0, 0, 0, ANSI_CHARSET, OUT_TT_PRECIS, 0, ANTIALIASED_QUALITY, 0, "Segoe UI");
    SelectObject(dc, bm); SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT); SetTextColor(dc, RGB(255, 255, 255));
    int x = 8, y = 0, row = FONT_PX + 16;
    for (int c = 32; c < 256; c++) {
        wchar_t w = (wchar_t)c; SIZE sz;
        GetTextExtentPoint32W(dc, &w, 1, &sz);
        if (x + sz.cx + 4 >= FONT_W) { x = 2; y += row; }
        TextOutW(dc, x, y, &w, 1);
        g_glyph[c].u0 = (float)x / FONT_W; g_glyph[c].v0 = (float)y / FONT_H;
        g_glyph[c].u1 = (float)(x + sz.cx) / FONT_W; g_glyph[c].v1 = (float)(y + sz.cy) / FONT_H;
        g_glyph[c].adv = (float)sz.cx;
        x += sz.cx + 4;
    }
    GdiFlush();
    for (int i = 0; i < FONT_W * FONT_H; i++) bits[i] = ((bits[i] & 0xFF) << 24) | 0x00FFFFFF;
    for (int yy = FONT_H - 6; yy < FONT_H; yy++) for (int xx = FONT_W - 6; xx < FONT_W; xx++) bits[yy * FONT_W + xx] = 0xFFFFFFFF;
    g_white_u = (FONT_W - 3.0f) / FONT_W; g_white_v = (FONT_H - 3.0f) / FONT_H;
    D3D11_TEXTURE2D_DESC td = { FONT_W, FONT_H, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    D3D11_SUBRESOURCE_DATA sd = { bits, FONT_W * 4, 0 };
    ID3D11Texture2D *tex = NULL;
    HRESULT hr = ID3D11Device_CreateTexture2D(g_dev, &td, &sd, &tex);
    if (SUCCEEDED(hr)) { hr = ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)tex, NULL, &g_font_srv); ID3D11Texture2D_Release(tex); }
    DeleteObject(font); DeleteObject(bm); DeleteDC(dc);
    return SUCCEEDED(hr);
}

// ---------------------------------------------------------------- window

// Loads a PNG (or any picture Windows can read). Returns a handle above 0, or 0.
uint32_t oc_texture_load(const uint8_t *path, size_t n) {
    if (!g_dev || n >= 1024 || g_ntex >= TEXTURES) return 0;
    char p[1024]; memcpy(p, path, n); p[n] = 0;
    wchar_t wp[1024] = { 0 };
    MultiByteToWideChar(CP_UTF8, 0, p, -1, wp, 1023);
    IWICImagingFactory *f = NULL; IWICBitmapDecoder *d = NULL; IWICBitmapFrameDecode *fr = NULL; IWICFormatConverter *conv = NULL;
    uint32_t handle = 0; uint8_t *px = NULL; UINT w = 0, h = 0;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&f))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(f, wp, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(d, 0, &fr))
        && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(f, &conv))
        && SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource *)fr, &GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))
        && SUCCEEDED(IWICFormatConverter_GetSize(conv, &w, &h)) && w && h && w <= 4096 && h <= 4096
        && (px = malloc((size_t)w * h * 4)) != NULL
        && SUCCEEDED(IWICFormatConverter_CopyPixels(conv, NULL, w * 4, w * h * 4, px))) {
        D3D11_TEXTURE2D_DESC td = { w, h, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0 };
        D3D11_SUBRESOURCE_DATA sd = { px, w * 4, 0 };
        ID3D11Texture2D *t = NULL;
        if (SUCCEEDED(ID3D11Device_CreateTexture2D(g_dev, &td, &sd, &t))) {
            if (SUCCEEDED(ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)t, NULL, &g_tex[g_ntex]))) handle = (uint32_t)++g_ntex;
            ID3D11Texture2D_Release(t);
        }
    }
    free(px); SAFE_RELEASE(conv); SAFE_RELEASE(fr); SAFE_RELEASE(d); SAFE_RELEASE(f);
    return handle;
}

static void set_capture(int on) {
    if (on == g_captured) return;
    g_captured = on;
    if (on) {
        RECT r; GetClientRect(g_hwnd, &r);
        MapWindowPoints(g_hwnd, NULL, (POINT *)&r, 2);
        ClipCursor(&r); while (ShowCursor(FALSE) >= 0) {}
        SetCursorPos((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    } else {
        ClipCursor(NULL); while (ShowCursor(TRUE) < 0) {}
    }
}

static LRESULT CALLBACK wndproc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CLOSE: g_open = 0; return 0;
    case WM_DESTROY: g_open = 0; return 0;
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (!(lp & (1 << 30))) g_key_edge[wp & 255] = 1;
        g_key[wp & 255] = 1;
        if (msg == WM_SYSKEYDOWN && wp == VK_F4) g_open = 0;
        return 0;
    case WM_KEYUP: case WM_SYSKEYUP: g_key[wp & 255] = 0; return 0;
    case WM_LBUTTONDOWN: g_mouse[0] = 1; g_mouse_edge[0] = 1; SetCapture(h); return 0;
    case WM_LBUTTONUP: g_mouse[0] = 0; ReleaseCapture(); return 0;
    case WM_RBUTTONDOWN: g_mouse[1] = 1; g_mouse_edge[1] = 1; return 0;
    case WM_RBUTTONUP: g_mouse[1] = 0; return 0;
    case WM_MBUTTONDOWN: g_mouse[2] = 1; g_mouse_edge[2] = 1; return 0;
    case WM_MBUTTONUP: g_mouse[2] = 0; return 0;
    case WM_MOUSEWHEEL: g_wheel += GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA; return 0;
    case WM_MOUSEMOVE: g_mx = GET_X_LPARAM(lp); g_my = GET_Y_LPARAM(lp); return 0;
    case WM_KILLFOCUS: g_focus = 0; memset(g_key, 0, sizeof g_key); memset(g_mouse, 0, sizeof g_mouse); set_capture(0); return 0;
    case WM_SETFOCUS: g_focus = 1; return 0;
    case WM_INPUT: {
        RAWINPUT ri; UINT sz = sizeof ri;
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &ri, &sz, sizeof(RAWINPUTHEADER)) != (UINT)-1 && ri.header.dwType == RIM_TYPEMOUSE && !(ri.data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
            g_dx += ri.data.mouse.lLastX; g_dy += ri.data.mouse.lLastY;
        }
        break;
    }
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static int make_targets(void) {
    ID3D11Texture2D *back = NULL;
    if (FAILED(IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D, (void **)&back))) return 0;
    ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)back, NULL, &g_rtv);
    ID3D11Texture2D_Release(back);
    D3D11_TEXTURE2D_DESC td = { (UINT)g_width, (UINT)g_height, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { g_samples, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0 };
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_msaa))) return 0;
    ID3D11Device_CreateRenderTargetView(g_dev, (ID3D11Resource *)g_msaa, NULL, &g_msaa_rtv);
    td.Format = DXGI_FORMAT_D32_FLOAT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_depth))) return 0;
    ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)g_depth, NULL, &g_dsv);
    return 1;
}

static void free_targets(void) {
    SAFE_RELEASE(g_rtv); SAFE_RELEASE(g_msaa_rtv); SAFE_RELEASE(g_msaa); SAFE_RELEASE(g_dsv); SAFE_RELEASE(g_depth);
}

static int make_pipeline(void) {
    ID3DBlob *vs = compile("vs_main", "vs_5_0"), *vss = compile("vs_shadow", "vs_5_0"), *vsk = compile("vs_sky", "vs_5_0"), *vs2 = compile("vs_2d", "vs_5_0");
    ID3DBlob *ps = compile("ps_main", "ps_5_0"), *psk = compile("ps_sky", "ps_5_0"), *ps2 = compile("ps_2d", "ps_5_0");
    if (!vs || !vss || !vsk || !vs2 || !ps || !psk || !ps2) return 0;
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, &g_vs);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vss), ID3D10Blob_GetBufferSize(vss), NULL, &g_vs_shadow);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vsk), ID3D10Blob_GetBufferSize(vsk), NULL, &g_vs_sky);
    ID3D11Device_CreateVertexShader(g_dev, ID3D10Blob_GetBufferPointer(vs2), ID3D10Blob_GetBufferSize(vs2), NULL, &g_vs_2d);
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, &g_ps);
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(psk), ID3D10Blob_GetBufferSize(psk), NULL, &g_ps_sky);
    ID3D11Device_CreatePixelShader(g_dev, ID3D10Blob_GetBufferPointer(ps2), ID3D10Blob_GetBufferSize(ps2), NULL, &g_ps_2d);
    D3D11_INPUT_ELEMENT_DESC el[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "MATID", 0, DXGI_FORMAT_R32_UINT, 0, 36, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3D11Device_CreateInputLayout(g_dev, el, 5, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), &g_il);
    D3D11_INPUT_ELEMENT_DESC el2[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3D11Device_CreateInputLayout(g_dev, el2, 3, ID3D10Blob_GetBufferPointer(vs2), ID3D10Blob_GetBufferSize(vs2), &g_il_2d);

    D3D11_BUFFER_DESC bd = { sizeof(FrameCB), D3D11_USAGE_DYNAMIC, D3D11_BIND_CONSTANT_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
    ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_cb_frame);
    bd.ByteWidth = sizeof(ObjCB);
    ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_cb_obj);

    D3D11_RASTERIZER_DESC rd = { D3D11_FILL_SOLID, D3D11_CULL_BACK, TRUE, 0, 0, 0, TRUE, FALSE, TRUE, FALSE };
    ID3D11Device_CreateRasterizerState(g_dev, &rd, &g_rs);
    rd.CullMode = D3D11_CULL_NONE;
    ID3D11Device_CreateRasterizerState(g_dev, &rd, &g_rs_nocull);
    rd.DepthBias = 600; rd.SlopeScaledDepthBias = 2.0f;
    ID3D11Device_CreateRasterizerState(g_dev, &rd, &g_rs_shadow);

    D3D11_DEPTH_STENCIL_DESC dd = { TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL };
    ID3D11Device_CreateDepthStencilState(g_dev, &dd, &g_ds);
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ID3D11Device_CreateDepthStencilState(g_dev, &dd, &g_ds_read);
    dd.DepthEnable = FALSE;
    ID3D11Device_CreateDepthStencilState(g_dev, &dd, &g_ds_off);

    D3D11_BLEND_DESC bl = { 0 };
    bl.RenderTarget[0].RenderTargetWriteMask = 15;
    ID3D11Device_CreateBlendState(g_dev, &bl, &g_bs_none);
    bl.RenderTarget[0].BlendEnable = TRUE;
    bl.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA; bl.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA; bl.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bl.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE; bl.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA; bl.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    ID3D11Device_CreateBlendState(g_dev, &bl, &g_bs_alpha);

    D3D11_SAMPLER_DESC sd = { 0 };
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
    ID3D11Device_CreateSamplerState(g_dev, &sd, &g_smp);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    ID3D11Device_CreateSamplerState(g_dev, &sd, &g_smp_point);
    sd.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT; sd.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    ID3D11Device_CreateSamplerState(g_dev, &sd, &g_smp_shadow);

    D3D11_TEXTURE2D_DESC td = { SHADOW_SIZE, SHADOW_SIZE, 1, 1, DXGI_FORMAT_R32_TYPELESS, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE, 0, 0 };
    ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &g_shadow_tex);
    D3D11_DEPTH_STENCIL_VIEW_DESC dvd = { DXGI_FORMAT_D32_FLOAT, D3D11_DSV_DIMENSION_TEXTURE2D };
    ID3D11Device_CreateDepthStencilView(g_dev, (ID3D11Resource *)g_shadow_tex, &dvd, &g_shadow_dsv);
    D3D11_SHADER_RESOURCE_VIEW_DESC svd = { 0 };
    svd.Format = DXGI_FORMAT_R32_FLOAT; svd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D; svd.Texture2D.MipLevels = 1;
    ID3D11Device_CreateShaderResourceView(g_dev, (ID3D11Resource *)g_shadow_tex, &svd, &g_shadow_srv);
    ID3D10Blob_Release(vs); ID3D10Blob_Release(vss); ID3D10Blob_Release(vsk); ID3D10Blob_Release(vs2);
    ID3D10Blob_Release(ps); ID3D10Blob_Release(psk); ID3D10Blob_Release(ps2);
    return 1;
}

// flags: 1 = hidden window (tests), 2 = no vsync. Returns 1 on success.
int32_t oc_open(int32_t width, int32_t height, const uint8_t *title, size_t n, int32_t flags) {
    SetProcessDPIAware();
    g_width = width; g_height = height; g_hidden = flags & 1; g_vsync = !(flags & 2) && !g_hidden;
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = wndproc; wc.hInstance = GetModuleHandleW(NULL); wc.lpszClassName = L"OpenCityBlood";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    RegisterClassW(&wc);
    wchar_t wtitle[256] = { 0 };
    MultiByteToWideChar(CP_UTF8, 0, (const char *)title, (int)n, wtitle, 255);
    RECT r = { 0, 0, width, height };
    DWORD style = WS_OVERLAPPEDWINDOW;
    AdjustWindowRect(&r, style, FALSE);
    g_hwnd = CreateWindowExW(0, wc.lpszClassName, wtitle, style, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, wc.hInstance, NULL);
    if (!g_hwnd) return 0;
    DXGI_SWAP_CHAIN_DESC sc = { 0 };
    sc.BufferCount = 2;
    sc.BufferDesc.Width = width; sc.BufferDesc.Height = height; sc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc.OutputWindow = g_hwnd; sc.SampleDesc.Count = 1; sc.Windowed = TRUE; sc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    D3D_FEATURE_LEVEL want = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &want, 1, D3D11_SDK_VERSION, &sc, &g_swap, &g_dev, NULL, &g_ctx);
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &want, 1, D3D11_SDK_VERSION, &sc, &g_swap, &g_dev, NULL, &g_ctx);
    if (FAILED(hr)) { fprintf(stderr, "oc_host: no Direct3D 11 device (0x%08lx)\n", (unsigned long)hr); return 0; }
    if (!make_targets() || !make_pipeline() || !make_font()) return 0;
    if (!g_hidden) {
        ShowWindow(g_hwnd, SW_SHOW);
        SetForegroundWindow(g_hwnd);
    }
    RAWINPUTDEVICE rid = { 1, 2, 0, g_hwnd };
    RegisterRawInputDevices(&rid, 1, sizeof rid);
    QueryPerformanceFrequency(&g_qpf); QueryPerformanceCounter(&g_qpc0);
    g_open = 1;
    return 1;
}

void oc_audio_close(void);

void oc_close(void) {
    if (!g_hwnd) return;
    set_capture(0);
    oc_audio_close();
    if (g_ctx) ID3D11DeviceContext_ClearState(g_ctx);
    for (int i = 0; i < g_nmesh; i++) { SAFE_RELEASE(g_meshes[i].vb); SAFE_RELEASE(g_meshes[i].ib); }
    free_targets();
    SAFE_RELEASE(g_swap); SAFE_RELEASE(g_ctx); SAFE_RELEASE(g_dev);
    DestroyWindow(g_hwnd); g_hwnd = NULL; g_open = 0;
}

// Handles window messages. Returns 0 once the window has been closed.
int32_t oc_pump(void) {
    memset(g_key_edge, 0, sizeof g_key_edge);
    memset(g_mouse_edge, 0, sizeof g_mouse_edge);
    g_dx = g_dy = g_wheel = 0;
    MSG m;
    while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (g_captured && g_focus) {
        RECT r; GetClientRect(g_hwnd, &r); MapWindowPoints(g_hwnd, NULL, (POINT *)&r, 2);
        SetCursorPos((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    }
    RECT c; GetClientRect(g_hwnd, &c);
    int w = c.right - c.left, h = c.bottom - c.top;
    if (w > 0 && h > 0 && (w != g_width || h != g_height) && !IsIconic(g_hwnd)) {
        g_width = w; g_height = h;
        ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, NULL);
        free_targets();
        IDXGISwapChain_ResizeBuffers(g_swap, 0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        make_targets();
    }
    return g_open;
}

int32_t oc_key_down(int32_t vk) { return g_key[vk & 255]; }
int32_t oc_key_pressed(int32_t vk) { return g_key_edge[vk & 255]; }
int32_t oc_mouse_down(int32_t b) { return b >= 0 && b < 5 ? g_mouse[b] : 0; }
int32_t oc_mouse_pressed(int32_t b) { return b >= 0 && b < 5 ? g_mouse_edge[b] : 0; }
int32_t oc_mouse_x(void) { return g_mx; }
int32_t oc_mouse_y(void) { return g_my; }
int32_t oc_mouse_dx(void) { return g_dx; }
int32_t oc_mouse_dy(void) { return g_dy; }
int32_t oc_mouse_wheel(void) { return g_wheel; }
void oc_mouse_capture(int32_t on) { set_capture(on && g_focus && !g_hidden); }
int32_t oc_width(void) { return g_width; }
int32_t oc_height(void) { return g_height; }
uint64_t oc_time_us(void) {
    LARGE_INTEGER c; QueryPerformanceCounter(&c);
    return (uint64_t)((c.QuadPart - g_qpc0.QuadPart) * 1000000.0 / (double)g_qpf.QuadPart);
}
void oc_sleep_ms(int32_t ms) { Sleep(ms < 0 ? 0 : (DWORD)ms); }

// ---------------------------------------------------------------- meshes

static int mesh_fill(Mesh *m, const Vertex *v, size_t nv, const uint32_t *idx, size_t ni) {
    D3D11_BUFFER_DESC bd = { (UINT)(nv * sizeof(Vertex)), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0 };
    D3D11_SUBRESOURCE_DATA sd = { v, 0, 0 };
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &m->vb))) return 0;
    bd.ByteWidth = (UINT)(ni * 4); bd.BindFlags = D3D11_BIND_INDEX_BUFFER; sd.pSysMem = idx;
    if (FAILED(ID3D11Device_CreateBuffer(g_dev, &bd, &sd, &m->ib))) return 0;
    m->nindex = (UINT)ni;
    float lo[3] = { 1e30f, 1e30f, 1e30f }, hi[3] = { -1e30f, -1e30f, -1e30f };
    for (size_t i = 0; i < nv; i++) {
        const float *p = &v[i].px;
        for (int k = 0; k < 3; k++) { if (p[k] < lo[k]) lo[k] = p[k]; if (p[k] > hi[k]) hi[k] = p[k]; }
    }
    float r = 0;
    for (int k = 0; k < 3; k++) { m->centre[k] = (lo[k] + hi[k]) * 0.5f; float d = (hi[k] - lo[k]) * 0.5f; r += d * d; }
    m->radius = sqrtf(r);
    return 1;
}

// Returns a handle above 0, or 0 when the mesh is empty or cannot be made.
uint32_t oc_mesh(const Vertex *v, size_t nv, const uint32_t *idx, size_t ni) {
    if (!g_dev || !nv || !ni) return 0;
    for (size_t i = 0; i < ni; i++) if (idx[i] >= nv) { fprintf(stderr, "oc_host: index %u out of range %zu\n", idx[i], nv); return 0; }
    int slot = -1;
    for (int i = 0; i < g_nmesh; i++) if (!g_meshes[i].used) { slot = i; break; }
    if (slot < 0) {
        if (g_nmesh == g_capmesh) { g_capmesh = g_capmesh ? g_capmesh * 2 : 256; g_meshes = realloc(g_meshes, g_capmesh * sizeof(Mesh)); }
        slot = g_nmesh++;
    }
    Mesh *m = &g_meshes[slot];
    memset(m, 0, sizeof *m);
    if (!mesh_fill(m, v, nv, idx, ni)) return 0;
    m->used = 1;
    return (uint32_t)slot + 1;
}

// The picture that material 11 of this mesh reads.
void oc_mesh_texture(uint32_t h, uint32_t tex) {
    if (h == 0 || h > (uint32_t)g_nmesh || tex > (uint32_t)g_ntex) return;
    g_meshes[h - 1].texture = (int)tex;
}

void oc_mesh_free(uint32_t h) {
    if (h == 0 || h > (uint32_t)g_nmesh) return;
    Mesh *m = &g_meshes[h - 1];
    SAFE_RELEASE(m->vb); SAFE_RELEASE(m->ib);
    m->used = 0;
}

// ---------------------------------------------------------------- frame

// p: eye.xyz, target.xyz, fov degrees, near, far, sun.xyz, sun colour.rgb, ambient.rgb,
//    sky top.rgb, horizon.rgb, fog density, night, cloud, wetness, time, shadow range  (30 floats)
void oc_begin(const float *p, size_t n) {
    g_ndraw = 0; g_nv2 = 0;
    if (n < 30) return;
    float view[16], proj[16];
    mat_lookat(view, p, p + 3);
    mat_perspective(proj, p[6] * 3.14159265f / 180.0f, (float)g_width / (float)g_height, p[7], p[8]);
    mat_mul(g_frame.viewproj, view, proj);
    mat_invert(g_frame.invvp, g_frame.viewproj);
    memcpy(g_frame.cam, p, 12); g_frame.cam[3] = p[28];
    memcpy(g_frame.sun_dir, p + 9, 12); v3_norm(g_frame.sun_dir);
    memcpy(g_frame.sun_col, p + 12, 12);
    memcpy(g_frame.ambient, p + 15, 12);
    memcpy(g_frame.sky_top, p + 18, 12);
    memcpy(g_frame.horizon, p + 21, 12); g_frame.horizon[3] = p[24];
    g_frame.params[0] = p[25]; g_frame.params[1] = p[26]; g_frame.params[2] = p[27]; g_frame.params[3] = 1.0f / SHADOW_SIZE;
    g_shadow_range = p[29] > 1 ? p[29] : 120.0f;
    // The shadow box follows what the camera looks at, snapped so edges do not swim.
    float fwd[3] = { p[3] - p[0], p[4] - p[1], p[5] - p[2] };
    v3_norm(fwd);
    float centre[3] = { p[0] + fwd[0] * g_shadow_range * 0.5f, 0.0f, p[2] + fwd[2] * g_shadow_range * 0.5f };
    float texel = 2.0f * g_shadow_range / SHADOW_SIZE;
    centre[0] = floorf(centre[0] / texel) * texel; centre[2] = floorf(centre[2] / texel) * texel;
    float leye[3] = { centre[0] + g_frame.sun_dir[0] * 400, centre[1] + g_frame.sun_dir[1] * 400, centre[2] + g_frame.sun_dir[2] * 400 };
    float lview[16], lproj[16];
    mat_lookat(lview, leye, centre);
    mat_ortho(lproj, g_shadow_range, 1.0f, 900.0f);
    mat_mul(g_frame.lightvp, lview, lproj);
    g_frame.nlights[0] = 0;
}

// A point light for this frame only, at most 32 (the extra ones are ignored: send the nearest first).
void oc_light(float x, float y, float z, float r, float g, float b, float radius) {
    int i = (int)g_frame.nlights[0];
    if (i >= 32) return;
    float *p = g_frame.light_pos[i], *c = g_frame.light_col[i];
    p[0] = x; p[1] = y; p[2] = z; p[3] = radius > 0.1f ? radius : 0.1f;
    c[0] = r; c[1] = g; c[2] = b; c[3] = 1;
    g_frame.nlights[0] = (float)(i + 1);
}

static void push_draw(uint32_t mesh, const float *model, uint32_t tint, int flags) {
    if (mesh == 0 || mesh > (uint32_t)g_nmesh || !g_meshes[mesh - 1].used) return;
    if (g_ndraw == g_capdraw) { g_capdraw = g_capdraw ? g_capdraw * 2 : 1024; g_draws = realloc(g_draws, g_capdraw * sizeof(DrawCmd)); }
    DrawCmd *d = &g_draws[g_ndraw++];
    d->mesh = mesh; d->flags = flags;
    memcpy(d->model, model, 64);
    d->tint[0] = (tint & 255) / 255.0f; d->tint[1] = ((tint >> 8) & 255) / 255.0f;
    d->tint[2] = ((tint >> 16) & 255) / 255.0f; d->tint[3] = ((tint >> 24) & 255) / 255.0f;
}

// model = scale, then roll (z), then pitch (x), then yaw (y), then translate. yaw = atan2(x, z).
void oc_draw(uint32_t mesh, float x, float y, float z, float yaw, float pitch, float roll, float sx, float sy, float sz, uint32_t tint, int32_t flags) {
    float s[16], rz[16], rx[16], ry[16], m[16];
    mat_identity(s); s[0] = sx; s[5] = sy; s[10] = sz;
    mat_identity(rz); rz[0] = cosf(roll); rz[1] = sinf(roll); rz[4] = -sinf(roll); rz[5] = cosf(roll);
    mat_identity(rx); rx[5] = cosf(pitch); rx[6] = sinf(pitch); rx[9] = -sinf(pitch); rx[10] = cosf(pitch);
    mat_identity(ry); ry[0] = cosf(yaw); ry[2] = -sinf(yaw); ry[8] = sinf(yaw); ry[10] = cosf(yaw);
    mat_mul(m, s, rz); mat_mul(m, m, rx); mat_mul(m, m, ry);
    m[12] = x; m[13] = y; m[14] = z;
    push_draw(mesh, m, tint, flags);
}

// A 16 float model matrix, row major, translation in elements 12..14.
void oc_draw_matrix(uint32_t mesh, const float *model, size_t n, uint32_t tint, int32_t flags) {
    if (n < 16) return;
    push_draw(mesh, model, tint, flags);
}

static int visible(const DrawCmd *d, const float *vp, float *dist) {
    const Mesh *m = &g_meshes[d->mesh - 1];
    const float *M = d->model;
    float c[3];
    for (int k = 0; k < 3; k++) c[k] = m->centre[0] * M[k] + m->centre[1] * M[4 + k] + m->centre[2] * M[8 + k] + M[12 + k];
    float s = 0;
    for (int r = 0; r < 3; r++) { float l = M[r * 4] * M[r * 4] + M[r * 4 + 1] * M[r * 4 + 1] + M[r * 4 + 2] * M[r * 4 + 2]; if (l > s) s = l; }
    float rad = m->radius * sqrtf(s);
    if (dist) { float dx = c[0] - g_frame.cam[0], dy = c[1] - g_frame.cam[1], dz = c[2] - g_frame.cam[2]; *dist = dx * dx + dy * dy + dz * dz; }
    for (int plane = 0; plane < 6; plane++) {
        float pl[4];
        for (int k = 0; k < 4; k++) {
            float w = vp[k * 4 + 3], a = vp[k * 4 + plane / 2];
            pl[k] = plane == 4 ? a : (plane % 2 ? w - a : w + a);
        }
        float len = sqrtf(pl[0] * pl[0] + pl[1] * pl[1] + pl[2] * pl[2]);
        if (pl[0] * c[0] + pl[1] * c[1] + pl[2] * c[2] + pl[3] < -rad * len) return 0;
    }
    return 1;
}

static void set_cb(ID3D11Buffer *b, const void *data, size_t n) {
    D3D11_MAPPED_SUBRESOURCE map;
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)b, 0, D3D11_MAP_WRITE_DISCARD, 0, &map))) {
        memcpy(map.pData, data, n);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)b, 0);
    }
}

static void issue(const DrawCmd *d) {
    Mesh *m = &g_meshes[d->mesh - 1];
    ObjCB o; memcpy(o.model, d->model, 64); memcpy(o.tint, d->tint, 16);
    set_cb(g_cb_obj, &o, sizeof o);
    UINT stride = sizeof(Vertex), off = 0;
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &m->vb, &stride, &off);
    ID3D11DeviceContext_IASetIndexBuffer(g_ctx, m->ib, DXGI_FORMAT_R32_UINT, 0);
    if (m->texture) ID3D11DeviceContext_PSSetShaderResources(g_ctx, 2, 1, &g_tex[m->texture - 1]);
    ID3D11DeviceContext_DrawIndexed(g_ctx, m->nindex, 0, 0);
}

static int far_first(const void *a, const void *b) {
    float x = ((const DrawCmd *)a)->dist, y = ((const DrawCmd *)b)->dist;
    return x < y ? 1 : x > y ? -1 : 0;
}

static void flush_2d(void) {
    if (!g_nv2) return;
    static int cap;
    if (g_nv2 > cap) {
        SAFE_RELEASE(g_vb_2d);
        cap = g_nv2 * 2 + 4096;
        D3D11_BUFFER_DESC bd = { (UINT)(cap * sizeof(Vert2)), D3D11_USAGE_DYNAMIC, D3D11_BIND_VERTEX_BUFFER, D3D11_CPU_ACCESS_WRITE, 0, 0 };
        ID3D11Device_CreateBuffer(g_dev, &bd, NULL, &g_vb_2d);
    }
    set_cb(g_vb_2d, g_v2, g_nv2 * sizeof(Vert2));
    UINT stride = sizeof(Vert2), off = 0;
    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_il_2d);
    ID3D11DeviceContext_IASetVertexBuffers(g_ctx, 0, 1, &g_vb_2d, &stride, &off);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_2d, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_2d, NULL, 0);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 1, 1, &g_font_srv);
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_nocull);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_ds_off, 0);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_alpha, NULL, 0xffffffff);
    ID3D11DeviceContext_Draw(g_ctx, (UINT)g_nv2, 0);
}

static char g_shot[1024];
static void write_shot(void) {
    if (!g_shot[0]) return;
    ID3D11Texture2D *back = NULL, *copy = NULL;
    IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D, (void **)&back);
    D3D11_TEXTURE2D_DESC td; ID3D11Texture2D_GetDesc(back, &td);
    td.Usage = D3D11_USAGE_STAGING; td.BindFlags = 0; td.CPUAccessFlags = D3D11_CPU_ACCESS_READ; td.MiscFlags = 0;
    ID3D11Device_CreateTexture2D(g_dev, &td, NULL, &copy);
    ID3D11DeviceContext_CopyResource(g_ctx, (ID3D11Resource *)copy, (ID3D11Resource *)back);
    D3D11_MAPPED_SUBRESOURCE map;
    if (SUCCEEDED(ID3D11DeviceContext_Map(g_ctx, (ID3D11Resource *)copy, 0, D3D11_MAP_READ, 0, &map))) {
        FILE *f = NULL; fopen_s(&f, g_shot, "wb");
        if (f) {
            int w = (int)td.Width, h = (int)td.Height, row = (w * 3 + 3) & ~3;
            BITMAPFILEHEADER fh = { 0x4D42, (DWORD)(54 + row * h), 0, 0, 54 };
            BITMAPINFOHEADER ih = { sizeof ih, w, h, 1, 24 };
            fwrite(&fh, 14, 1, f); fwrite(&ih, 40, 1, f);
            uint8_t *line = calloc(1, row);
            for (int y = h - 1; y >= 0; y--) {
                const uint8_t *s = (const uint8_t *)map.pData + (size_t)y * map.RowPitch;
                for (int x = 0; x < w; x++) { line[x * 3] = s[x * 4 + 2]; line[x * 3 + 1] = s[x * 4 + 1]; line[x * 3 + 2] = s[x * 4]; }
                fwrite(line, 1, row, f);
            }
            free(line); fclose(f);
        } else fprintf(stderr, "oc_host: cannot write %s\n", g_shot);
        ID3D11DeviceContext_Unmap(g_ctx, (ID3D11Resource *)copy, 0);
    }
    ID3D11Texture2D_Release(copy); ID3D11Texture2D_Release(back);
    g_shot[0] = 0;
}

// The next oc_end also writes the finished picture as a BMP file.
void oc_screenshot(const uint8_t *path, size_t n) {
    if (n >= sizeof g_shot) return;
    memcpy(g_shot, path, n); g_shot[n] = 0;
}

int32_t oc_draw_count(void) { return g_ndraw; }

void oc_end(void) {
    if (!g_ctx) return;
    set_cb(g_cb_frame, &g_frame, sizeof g_frame);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 0, 1, &g_cb_frame);
    ID3D11DeviceContext_PSSetConstantBuffers(g_ctx, 0, 1, &g_cb_frame);
    ID3D11DeviceContext_VSSetConstantBuffers(g_ctx, 1, 1, &g_cb_obj);
    ID3D11DeviceContext_IASetPrimitiveTopology(g_ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11SamplerState *smps[3] = { g_smp_shadow, g_smp, g_smp_point };
    ID3D11DeviceContext_PSSetSamplers(g_ctx, 0, 3, smps);
    ID3D11ShaderResourceView *none[2] = { NULL, NULL };
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 2, none);

    // Shadows.
    D3D11_VIEWPORT sv = { 0, 0, SHADOW_SIZE, SHADOW_SIZE, 0, 1 };
    ID3D11DeviceContext_ClearDepthStencilView(g_ctx, g_shadow_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 0, NULL, g_shadow_dsv);
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &sv);
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_shadow);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_ds, 0);
    ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_none, NULL, 0xffffffff);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_il);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_shadow, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, NULL, NULL, 0);
    for (int i = 0; i < g_ndraw; i++)
        if (!(g_draws[i].flags & (DRAW_BLEND | DRAW_NO_SHADOW)) && visible(&g_draws[i], g_frame.lightvp, NULL)) issue(&g_draws[i]);

    // Sky, then the world.
    D3D11_VIEWPORT vp = { 0, 0, (float)g_width, (float)g_height, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(g_ctx, 1, &vp);
    float black[4] = { 0, 0, 0, 1 };
    ID3D11DeviceContext_ClearRenderTargetView(g_ctx, g_msaa_rtv, black);
    ID3D11DeviceContext_ClearDepthStencilView(g_ctx, g_dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_msaa_rtv, g_dsv);
    ID3D11DeviceContext_PSSetShaderResources(g_ctx, 0, 1, &g_shadow_srv);
    ID3D11DeviceContext_RSSetState(g_ctx, g_rs_nocull);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_ds_off, 0);
    ID3D11DeviceContext_IASetInputLayout(g_ctx, NULL);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs_sky, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps_sky, NULL, 0);
    ID3D11DeviceContext_Draw(g_ctx, 3, 0);

    ID3D11DeviceContext_IASetInputLayout(g_ctx, g_il);
    ID3D11DeviceContext_VSSetShader(g_ctx, g_vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(g_ctx, g_ps, NULL, 0);
    ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_ds, 0);
    DrawCmd *blend = NULL; int nblend = 0, capblend = 0;
    for (int i = 0; i < g_ndraw; i++) {
        DrawCmd *d = &g_draws[i];
        float dist;
        if (!visible(d, g_frame.viewproj, &dist)) continue;
        if (d->flags & DRAW_BLEND || d->tint[3] < 0.999f) {
            if (nblend == capblend) { capblend = capblend ? capblend * 2 : 64; blend = realloc(blend, capblend * sizeof(DrawCmd)); }
            blend[nblend] = *d; blend[nblend++].dist = dist;
            continue;
        }
        ID3D11DeviceContext_RSSetState(g_ctx, d->flags & DRAW_NO_CULL ? g_rs_nocull : g_rs);
        issue(d);
    }
    if (nblend) {
        qsort(blend, nblend, sizeof(DrawCmd), far_first);
        ID3D11DeviceContext_OMSetDepthStencilState(g_ctx, g_ds_read, 0);
        ID3D11DeviceContext_OMSetBlendState(g_ctx, g_bs_alpha, NULL, 0xffffffff);
        for (int i = 0; i < nblend; i++) {
            ID3D11DeviceContext_RSSetState(g_ctx, blend[i].flags & DRAW_NO_CULL ? g_rs_nocull : g_rs);
            issue(&blend[i]);
        }
    }
    free(blend);

    ID3D11Texture2D *back = NULL;
    IDXGISwapChain_GetBuffer(g_swap, 0, &IID_ID3D11Texture2D, (void **)&back);
    ID3D11DeviceContext_ResolveSubresource(g_ctx, (ID3D11Resource *)back, 0, (ID3D11Resource *)g_msaa, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
    ID3D11Texture2D_Release(back);
    ID3D11DeviceContext_OMSetRenderTargets(g_ctx, 1, &g_rtv, NULL);
    flush_2d();
    write_shot();
    IDXGISwapChain_Present(g_swap, g_vsync ? 1 : 0, 0);
}

// ---------------------------------------------------------------- 2D overlay (pixels, origin top left, colour 0xAABBGGRR)

static void v2(float x, float y, float u, float v, uint32_t c) {
    if (g_nv2 == g_capv2) { g_capv2 = g_capv2 ? g_capv2 * 2 : 4096; g_v2 = realloc(g_v2, g_capv2 * sizeof(Vert2)); }
    Vert2 *p = &g_v2[g_nv2++];
    p->x = x / g_width * 2.0f - 1.0f; p->y = 1.0f - y / g_height * 2.0f; p->u = u; p->v = v; p->color = c;
}

void oc_tri(float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c) {
    v2(x1, y1, g_white_u, g_white_v, c); v2(x2, y2, g_white_u, g_white_v, c); v2(x3, y3, g_white_u, g_white_v, c);
}

void oc_rect(float x, float y, float w, float h, uint32_t c) {
    oc_tri(x, y, x + w, y, x + w, y + h, c); oc_tri(x, y, x + w, y + h, x, y + h, c);
}

static uint32_t next_cp(const uint8_t *s, size_t n, size_t *i) {
    uint8_t c = s[(*i)++];
    if (c < 0x80) return c;
    int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : 1;
    uint32_t cp = c & (0x3F >> more);
    while (more-- && *i < n) cp = (cp << 6) | (s[(*i)++] & 0x3F);
    return cp < 256 ? cp : '?';
}

float oc_text_width(const uint8_t *s, size_t n, float size) {
    float w = 0, k = size / (float)(FONT_PX * 4 / 3);
    for (size_t i = 0; i < n;) { uint32_t c = next_cp(s, n, &i); if (c >= 32) w += g_glyph[c].adv * k; }
    return w;
}

// size is the height of the line in pixels.
void oc_text(float x, float y, float size, uint32_t color, const uint8_t *s, size_t n) {
    float k = size / (float)(FONT_PX * 4 / 3);
    for (size_t i = 0; i < n;) {
        uint32_t c = next_cp(s, n, &i);
        if (c < 32) continue;
        float w = (g_glyph[c].u1 - g_glyph[c].u0) * FONT_W * k, h = (g_glyph[c].v1 - g_glyph[c].v0) * FONT_H * k;
        float u0 = g_glyph[c].u0, v0 = g_glyph[c].v0, u1 = g_glyph[c].u1, v1 = g_glyph[c].v1;
        v2(x, y, u0, v0, color); v2(x + w, y, u1, v0, color); v2(x + w, y + h, u1, v1, color);
        v2(x, y, u0, v0, color); v2(x + w, y + h, u1, v1, color); v2(x, y + h, u0, v1, color);
        x += g_glyph[c].adv * k;
    }
}
