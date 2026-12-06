// dawn_mobile.slang — Dawnlings mobile shaders (mugfx/mobile vk_mobile ABI)
#include "../../mugfx/mu_lib/mu/shaders/common.slang"
#include "../../mugfx/mu_lib/mu/shaders/post.slang"
#include "../../mugfx/mu_lib/mu/shaders/format.slang"

[[vk::binding(0, 0)]] Texture2D         g_t0; // paper / bloom_src / comp_col
[[vk::binding(1, 0)]] Texture2D         g_t1; // sdf0 / comp_bloom
[[vk::binding(2, 0)]] Texture2D         g_t2; // sdf1
[[vk::binding(3, 0)]] Texture2D         g_t3; // sdf2
[[vk::binding(4, 0)]] Texture2D         g_t4; // sdf3
[[vk::binding(5, 0)]] Texture2D         g_t5; // pal
[[vk::binding(6, 0)]] Texture2D         g_t6; // wake
[[vk::binding(7, 0)]] Texture2D         g_t7; // marks / sprite_atlas / font

[[vk::binding(0, 1)]] SamplerState      g_samp_lin;
[[vk::binding(1, 1)]] SamplerState      g_samp_rep;
struct FrameData {
    float4 cam;         // x, y, scale, tilt
    float4 view;        // res_x, res_y, base_scale, ref_y
    float4 state;       // time, dawn (0..1), aurora (0..1), zoom
    float4 world_dim;   // level_w, level_h, cell, frontier
    float4 grid_dim;    // nx, ny, px_world, px_sky
    float4 tint_night;  // rgb playTint, w paper_strength
    float4 style;       // lip, scallop, scallop_freq, bands

    float4 sky_top;
    float4 sky_mid;
    float4 sky_hor;
    float4 sky_sun;

    float4 hills_base[4];
    float4 hills_f[4];
    float4 hills_col[4];

    float4 dusk[4];
    float4 water_col[3];
    float4 waters[8];

    uint   water_count;
    uint   sdf_id0;
    uint   sdf_id1;
    uint   sdf_id2;
    uint   sdf_id3;
    uint   wake_id;
    uint   pal_id;
    uint   paper_id;
    uint   marks_id;
    uint   atlas_id;
    uint   linear_samp;
    uint   nearest_samp;
    uint   mirror_samp;
    uint   font_id;
    uint   pad1;
    uint   pad2;
};
[[vk::binding(1, 3)]] ConstantBuffer<FrameData> g_fd;

struct SpriteRec {
    float4 pos_size;
    float4 anchor_rot;
    float4 uv;
    float4 color;
    float4 fx;
};

struct BlobVert {
    float4 pos_uv;
    float4 g_mode;
    float4 col_top;
    float4 col_bot;
};

struct MobilePush {
    float4 extra;
    float4 cam;
    float4 view;
    uint   u0;
    uint   u1;
    uint   u2;
    uint   u3;
};
[[vk::push_constant]] MobilePush push;

struct ScreenOut {
    float4 clip : SV_Position;
    float2 uv   : TEXCOORD0;
    float2 wp   : TEXCOORD1;
    float2 s    : TEXCOORD2;
};

[shader("vertex")]
ScreenOut vs_screen(uint vid : SV_VertexID) {
    ScreenOut o;
    // vk_mobile uses positive-height viewport (+Y down in NDC)
    float2 uv = float2((vid << 1) & 2u, vid & 2u);
    float2 sc = (uv - 0.5) * push.view.xy;
    float2 d  = sc / max(push.cam.z, 1e-4);
    float  ct = cos(push.cam.w), st = sin(push.cam.w);
    o.uv   = uv;
    o.wp   = push.cam.xy + float2(ct * d.x + st * d.y, -st * d.x + ct * d.y);
    o.s    = sc / max(push.view.z, 1e-4);
    o.clip = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return o;
}

float4 sample_paper_a(float2 p) {
    return g_t0.SampleLevel(g_samp_rep, p / 210.0, 0.0);
}

float4 sample_paper_b(float2 p) {
    float2 q = float2(p.x * 0.8 + p.y * 0.6, -p.x * 0.6 + p.y * 0.8);
    return g_t0.SampleLevel(g_samp_rep, q / 620.0, 0.0);
}

float4 sample_marks(float2 p, float sz) {
    return g_t7.SampleLevel(g_samp_rep, p / sz, 0.0);
}

float3 wake_mix_lite(float3 col, float2 wp) {
    float2 wuv = float2((wp.x - g_fd.world_dim.x) / g_fd.world_dim.y, wp.y / 2688.0);
    float wk = g_t6.SampleLevel(g_samp_lin, wuv, 0.0).r;
    float wv = smoothstep(0.45, 0.55, wk);
    if (wv >= 0.998) return col * g_fd.tint_night.rgb;
    if (wv <= 0.002) return dusk_map(col);
    return lerp(dusk_map(col), col * g_fd.tint_night.rgb, wv);
}

float paper_shade(float4 pa, float4 pb) {
    return 1.0 + (pa.r - 0.5) * 0.14 + (pa.g - 0.5) * 0.18 + (pb.b - 0.5) * 0.08;
}

float3 dusk_map(float3 c) {
    float l = dot(c, float3(0.299, 0.587, 0.114));
    float3 r = lerp(g_fd.dusk[0].rgb, g_fd.dusk[1].rgb, smoothstep(0.05, 0.38, l));
    r = lerp(r, g_fd.dusk[2].rgb, smoothstep(0.32, 0.66, l));
    r = lerp(r, g_fd.dusk[3].rgb, smoothstep(0.62, 0.98, l));
    return r;
}

float3 wake_mix(float3 col, float2 wp, float4 pa, float4 pb) {
    float2 wuv = float2((wp.x - g_fd.world_dim.x) / g_fd.world_dim.y, wp.y / 2688.0);
    float wk = g_t6.SampleLevel(g_samp_lin, wuv, 0.0).r;
    float wn = wk + (pa.a - 0.5) * 0.08 + (pb.b - 0.5) * 0.06;
    float wv = smoothstep(0.45, 0.55, wn);
    if (wv >= 0.998) col *= g_fd.tint_night.rgb;
    else if (wv <= 0.002) col = dusk_map(col);
    else col = lerp(dusk_map(col), col * g_fd.tint_night.rgb, wv);
    if (wv > 0.002 && wv < 0.998) {
        float frontier = (1.0 - smoothstep(0.0, 0.045, abs(wn - 0.5))) * smoothstep(0.26, 0.58, pa.a) * g_fd.world_dim.w;
        col = lerp(col, float3(1.0, 0.96, 0.78), frontier * 0.85);
    }
    return col;
}

void sdf_chunk_uv(float2 wp, out int ci, out float2 uv) {
    float lx = wp.x - g_fd.world_dim.x;
    ci = clamp(int(floor(lx / 1024.0)), 0, 3);
    float chunk_x = lx - float(ci) * 1024.0 + 32.0;
    uv = (float2(chunk_x, wp.y) / g_fd.world_dim.z + 0.5) / g_fd.grid_dim.xy;
}

float2 sdf_read(int ci, float2 uv) {
    if (ci == 0) return g_t1.SampleLevel(g_samp_lin, uv, 0.0).rg;
    if (ci == 1) return g_t2.SampleLevel(g_samp_lin, uv, 0.0).rg;
    if (ci == 2) return g_t3.SampleLevel(g_samp_lin, uv, 0.0).rg;
    return g_t4.SampleLevel(g_samp_lin, uv, 0.0).rg;
}

float2 sdf_sample(float2 wp) {
    int ci; float2 uv;
    sdf_chunk_uv(wp, ci, uv);
    return sdf_read(ci, uv);
}

// ---- 1. SKY & PARALLAX WATERCOLOR HILLS ----

void eval_hill(int k, float2 s, float zoom, out float x, out float y, out float ed) {
    float4 hb = g_fd.hills_base[k];
    float4 hf = g_fd.hills_f[k];
    float  par = hb.z;
    float  zf  = 1.0 + (zoom - 1.0) * min(1.0, par * 1.6);
    float2 q   = s / zf;
    x = q.x + (g_fd.cam.x + g_fd.hills_base[0].w) * par;
    y = q.y + (g_fd.cam.y - g_fd.view.w) * par * 0.55;
    float hy = hb.x - hb.y * (0.6 * sin(x * hf.x + hf.y) + 0.4 * sin(x * hf.z + hf.w));
    ed = y - hy;
}

float3 shade_hill(int k, float x, float y, float ed) {
    float2 lp = float2(x, y) + float(k) * 517.0;
    float4 la = sample_paper_a(lp);
    float  edge = ed + (la.g - 0.5) * 4.2 + (la.a - 0.5) * 1.8;
    float3 c = g_fd.hills_col[k].rgb;
    float  crest = 1.0 - smoothstep(0.0, 72.0, edge + (la.a - 0.5) * 40.0);
    c = lerp(c, c * 1.10 + 0.05, crest * 0.68);
    c = lerp(c, c * 0.90, smoothstep(70.0, 280.0, edge) * 0.55);
    return c * paper_shade(la, la);
}

float3 composite_hill(float3 col, int k, float x, float y, float ed) {
    if (ed < -12.0) return col;
    float shd = 0.0;
    if (ed < 7.0) {
        float4 hb = g_fd.hills_base[k];
        float4 hf = g_fd.hills_f[k];
        float hy_sh = hb.x - hb.y * (0.6 * sin((x - 5.0) * hf.x + hf.y) + 0.4 * sin((x - 5.0) * hf.z + hf.w));
        shd = (1.0 - smoothstep(0.0, 12.0, hy_sh - (y - 9.0))) * 0.16;
    }
    if (ed < -9.0) return col * (1.0 - shd);
    float2 lp = float2(x, y) + float(k) * 517.0;
    float4 la = sample_paper_a(lp);
    float  edge = ed + (la.g - 0.5) * 4.2 + (la.a - 0.5) * 1.8;
    float  inside = smoothstep(-0.9, 0.9, edge);
    col *= 1.0 - shd * (1.0 - inside);
    float3 c = g_fd.hills_col[k].rgb;
    float  crest = 1.0 - smoothstep(0.0, 72.0, edge + (la.a - 0.5) * 40.0);
    c = lerp(c, c * 1.10 + 0.05, crest * 0.68);
    c = lerp(c, c * 0.90, smoothstep(70.0, 280.0, edge) * 0.55);
    return lerp(col, c * paper_shade(la, la), inside);
}

float3 shade_sky_bg(float2 s, float2 view_half) {
    float time = g_fd.state.x;
    float dawn = g_fd.state.y;
    float aurora = g_fd.state.z;
    float2 sp = s + float2(g_fd.cam.x + g_fd.hills_base[0].w, g_fd.cam.y) * 0.02;
    float4 pa = sample_paper_a(sp);
    float4 pb = sample_paper_b(sp);
    float t = (s.y + view_half.y) / (2.0 * view_half.y);
    float td = t + (pa.a - 0.5) * 0.07 + (pb.b - 0.5) * 0.09;
    float3 col = lerp(g_fd.sky_top.rgb, g_fd.sky_mid.rgb, smoothstep(0.05, 0.58, td));
    col = lerp(col, g_fd.sky_hor.rgb, smoothstep(0.50, 0.98, td));
    float tooth = smoothstep(0.28, 0.62, pa.a);

    float night = 1.0 - smoothstep(0.14, 0.48, dawn);
    if (aurora > 0.01 && s.y < view_half.y * 0.05) {
        float aur = (1.0 - smoothstep(0.28, 0.64, dawn)) * aurora;
        if (aur > 0.005) {
            float ax = (s.x + (g_fd.cam.x + g_fd.hills_base[0].w) * 0.02) * 0.0032 + time * 0.03;
            float sy_w = sin(s.y * 0.02 + time * 0.4) * 2.0;
            for (int a = 0; a < 3; a++) {
                float fa = float(a);
                float yc = -view_half.y * (0.56 - 0.16 * fa) + sin(ax * (1.3 + fa * 0.7) + fa * 2.1) * 34.0;
                float band = smoothstep(82.0, 0.0, abs(s.y - yc + 24.0)) * smoothstep(-58.0, 10.0, s.y - yc + 58.0);
                float rays = 0.60 + 0.40 * sin(s.x * 0.04 + fa * 2.7 + sy_w);
                float3 ac = lerp(float3(0.35, 0.88, 0.68), float3(0.72, 0.48, 0.94), fa * 0.5);
                col = lerp(col, ac, band * rays * (0.5 + 0.5 * tooth) * 0.46 * aur);
            }
        }
    }

    if (night > 0.001 && s.y < view_half.y * 0.45) {
        float2 gp = (s + float2(g_fd.cam.x + g_fd.hills_base[0].w, g_fd.cam.y) * 0.012) / 96.0;
        float2 id = floor(gp);
        float2 f  = frac(gp) - 0.5;
        float3 p3 = frac(float3(id.xyx) * 0.1031);
        p3 += dot(p3, p3.yzx + 33.33);
        float h = frac((p3.x + p3.y) * p3.z);
        if (h >= 0.54) {
            float2 off = frac(float2(p3.y * 1.7 + 0.13, p3.z * 2.3 + 0.29)) - 0.5;
            float2 q = (f - off * 0.7) * 96.0;
            float sz = 1.1 + 2.1 * h * h;
            if (dot(q, q) < sz * sz) {
                float tw = 0.65 + 0.35 * sin(time * (0.9 + h * 1.5) + h * 37.0);
                float star = 1.0 - smoothstep(sz * 0.45, sz, length(q));
                float keep = 1.0 - smoothstep(-view_half.y * 0.15, view_half.y * 0.45, s.y);
                col = lerp(col, float3(1.0, 0.96, 0.86), saturate(star) * keep * tw * night);
            }
        }

        float2 mp = s - float2(-view_half.x * 0.50, lerp(-view_half.y * 0.48, -view_half.y * 1.45, smoothstep(0.05, 0.52, dawn)));
        if (dot(mp, mp) < 48400.0) {
            float mr = length(mp) + (pb.b - 0.5) * 2.2;
            float halo = exp(-max(mr - 44.0, 0.0) * 0.032) * 0.18;
            col += float3(0.84, 0.80, 0.96) * halo * night;
            if (mr < 46.0) {
                float moon = 1.0 - smoothstep(-0.9, 0.9, mr - 44.0);
                float3 mc = float3(0.95, 0.92, 0.98) * (1.0 + (pa.r - 0.5) * 0.10);
                mc = lerp(mc, float3(0.80, 0.76, 0.90), (1.0 - smoothstep(6.0, 9.0, length(mp - float2(-11.0, -7.0)))) * 0.65);
                mc = lerp(mc, float3(0.80, 0.76, 0.90), (1.0 - smoothstep(4.0, 5.5, length(mp - float2(13.0, 9.0)))) * 0.65);
                col = lerp(col, mc, moon * night);
            }
        }
    }

    float day = smoothstep(0.16, 0.52, dawn);
    if (day > 0.001) {
        float2 c = float2(view_half.x * 0.34, lerp(view_half.y * 0.95, -view_half.y * 0.42, smoothstep(0.16, 0.98, dawn)));
        float2 v = s - c;
        if (dot(v, v) < 90000.0) {
            float ang = atan2(v.y, v.x);
            float r = length(v);
            float rw = r + (pb.b - 0.5) * 4.0 + sin(ang * 5.0 + 1.0) * 1.2;
            col = lerp(col, g_fd.sky_sun.rgb, (1.0 - smoothstep(130.0, 290.0, rw)) * 0.25 * day);
            float3 cray = lerp(float3(1.0, 0.68, 0.45), float3(1.0, 0.82, 0.48), 0.5 + 0.5 * sin(ang * 3.0));
            for (int r_i = 0; r_i < 2; r_i++) {
                float rr = 124.0 + float(r_i) * 34.0 + sin(ang * (2.0 + float(r_i)) + float(r_i) * 2.1) * 2.8;
                float ring = 1.0 - smoothstep(1.0, 2.4, abs(rw - rr));
                col = lerp(col, cray, ring * (0.55 - float(r_i) * 0.18) * day);
            }
            float disc = 1.0 - smoothstep(-0.9, 0.9, rw - 88.0);
            col = lerp(col, g_fd.sky_sun.rgb, disc * day);
        }
    }
    return col * paper_shade(pa, pb);
}

[shader("fragment")]
float4 fs_sky(ScreenOut i) : SV_Target0 {
    float2 sd = sdf_sample(i.wp);
    if (sd.r < -10.0 || sd.g < -8.0) return float4(0.0, 0.0, 0.0, 1.0);
    float2 view_half = g_fd.view.xy * 0.5 / g_fd.view.z;
    float2 s = i.s;
    float zoom = g_fd.state.w;

    float x3, y3, ed3;
    eval_hill(3, s, zoom, x3, y3, ed3);
    if (ed3 > 8.0) return float4(shade_hill(3, x3, y3, ed3), 1.0);

    float x2, y2, ed2;
    eval_hill(2, s, zoom, x2, y2, ed2);
    if (ed2 > 8.0) {
        float3 col = shade_hill(2, x2, y2, ed2);
        return float4(composite_hill(col, 3, x3, y3, ed3), 1.0);
    }

    float x1, y1, ed1;
    eval_hill(1, s, zoom, x1, y1, ed1);
    if (ed1 > 8.0) {
        float3 col = shade_hill(1, x1, y1, ed1);
        col = composite_hill(col, 2, x2, y2, ed2);
        return float4(composite_hill(col, 3, x3, y3, ed3), 1.0);
    }

    float x0, y0, ed0;
    eval_hill(0, s, zoom, x0, y0, ed0);
    float3 col;
    if (ed0 > 8.0) {
        col = shade_hill(0, x0, y0, ed0);
    } else {
        col = shade_sky_bg(s, view_half);
        col = composite_hill(col, 0, x0, y0, ed0);
    }
    col = composite_hill(col, 1, x1, y1, ed1);
    col = composite_hill(col, 2, x2, y2, ed2);
    col = composite_hill(col, 3, x3, y3, ed3);
    return float4(col, 1.0);
}

// ---- 2. CAVERN BACKDROP ----

[shader("fragment")]
float4 fs_back(ScreenOut i) : SV_Target0 {
    float2 p = i.wp;
    int ci; float2 suv;
    sdf_chunk_uv(p, ci, suv);
    float2 sd = sdf_read(ci, suv);
    float dW = sd.r, dB = sd.g;
    if (dW < -7.0 || (dW > 22.0 && dB > 7.0)) discard;

    float2 step_uv = 1.0 / (g_fd.world_dim.z * g_fd.grid_dim.xy);
    float shW = smoothstep(7.0, -6.0, sdf_read(ci, suv - float2(7.0, 11.0) * step_uv).r);
    if (dB > 7.0) {
        float a = shW * 0.18;
        return float4(float3(0.05, 0.03, 0.12) * a, a);
    }

    float4 pa = sample_paper_a(p + 71.0);
    float4 pb = sample_paper_b(p + 133.0);
    float wob = (pb.b - 0.5) * 3.2 + (pa.a - 0.5) * 1.4;
    float e = max(g_fd.grid_dim.z, 0.6);
    float alpha = smoothstep(e, -e, dB + wob);
    float bx = saturate((p.x - g_fd.world_dim.x) / g_fd.world_dim.y);

    float rimT = 16.0 + (pb.b - 0.5) * 9.0;
    float sr = smoothstep(-e, e, dW - rimT);
    float3 col;
    if (sr <= 0.002) {
        col = g_t5.SampleLevel(g_samp_lin, float2(bx, 8.5 / 12.0), 0.0).rgb;
    } else if (sr >= 0.998) {
        float3 b_deep = g_t5.SampleLevel(g_samp_lin, float2(bx, 9.5 / 12.0), 0.0).rgb;
        float3 b_mark = g_t5.SampleLevel(g_samp_lin, float2(bx, 10.5 / 12.0), 0.0).rgb;
        float4 mk = sample_marks(p + 400.0, 380.0);
        col = lerp(b_deep, b_mark, mk.b * 0.42);
    } else {
        float3 b_rim  = g_t5.SampleLevel(g_samp_lin, float2(bx, 8.5 / 12.0), 0.0).rgb;
        float3 b_deep = g_t5.SampleLevel(g_samp_lin, float2(bx, 9.5 / 12.0), 0.0).rgb;
        float3 b_mark = g_t5.SampleLevel(g_samp_lin, float2(bx, 10.5 / 12.0), 0.0).rgb;
        col = lerp(b_rim, b_deep, sr);
        float4 mk = sample_marks(p + 400.0, 380.0);
        col = lerp(col, b_mark, mk.b * 0.42 * sr);
    }
    col *= 1.0 - 0.36 * shW;
    col *= paper_shade(pa, pb);
    col = wake_mix(col, p, pa, pb);
    return float4(col * alpha, alpha);
}

// ---- 3. TERRAIN ----

[shader("fragment")]
float4 fs_terrain(ScreenOut i) : SV_Target0 {
    float2 p = i.wp;
    int ci; float2 suv;
    sdf_chunk_uv(p, ci, suv);
    float d0 = sdf_read(ci, suv).r;
    if (d0 > 10.0) discard;

    float4 pa = sample_paper_a(p);
    float4 pb = sample_paper_b(p);
    float wob = (pb.b - 0.5) * 3.8 + (pa.a - 0.5) * 1.5;
    float d = d0 + wob - 1.8;
    float aa = max(g_fd.grid_dim.z * 0.95, 0.7);
    float alpha = smoothstep(aa, -aa, d);
    if (alpha <= 0.002) discard;

    float bx = saturate((p.x - g_fd.world_dim.x) / g_fd.world_dim.y);

    /* Fast path for deep solid rock (d < -125): skip SDF gradients, shadow tap, & upper strata */
    if (d0 < -125.0) {
        float3 pal4 = g_t5.SampleLevel(g_samp_lin, float2(bx, 4.5 / 12.0), 0.0).rgb;
        float3 pal7 = g_t5.SampleLevel(g_samp_lin, float2(bx, 7.5 / 12.0), 0.0).rgb;
        float4 mk = sample_marks(p, 320.0);
        float vein = smoothstep(0.40, 0.72, mk.b) * (0.5 + 0.5 * sin(-d * 0.032 + p.x * 0.004 + pa.a * 3.0));
        float3 col = lerp(pal4, pal7, mk.r * 0.14 + vein * 0.28);
        col *= paper_shade(pa, pb);
        col = wake_mix(col, p, pa, pb);
        return float4(col * alpha, alpha);
    }

    float2 step_uv = 1.0 / (g_fd.world_dim.z * g_fd.grid_dim.xy);
    float2 g = float2(
        sdf_read(ci, suv + float2(3.0, 0.0) * step_uv).r - d0,
        sdf_read(ci, suv + float2(0.0, 3.0) * step_uv).r - d0
    );
    float2 n = g / max(length(g), 1e-4);
    float up = -n.y;
    float depth = -d;

    float lipMask = smoothstep(0.18, 0.60, up);
    float lipT = 0.0;
    if (lipMask > 0.002) {
        float scal = sqrt(abs(sin(p.x * g_fd.style.z + pb.b * 1.5)));
        lipT = lipMask * (g_fd.style.x + g_fd.style.y * scal);
    }
    float bs = g_fd.style.w;
    float b1 = lipMask * (g_fd.style.x + g_fd.style.y * 0.4) + (28.0 + (pb.b - 0.5) * 10.0) * bs;
    float b2 = b1 + (34.0 + (pa.a - 0.5) * 10.0) * bs;
    float b3 = b2 + (38.0 - (pb.b - 0.5) * 12.0) * bs;

    float e = max(g_fd.grid_dim.z, 0.6);
    float sLip = smoothstep(-e, e, depth - lipT);
    float s1   = smoothstep(-e, e, depth - b1);
    float s2   = smoothstep(-e, e, depth - b2);
    float s3   = smoothstep(-e, e, depth - b3);

    float3 col;
    if (s3 >= 0.998) {
        col = g_t5.SampleLevel(g_samp_lin, float2(bx, 4.5 / 12.0), 0.0).rgb;
    } else {
        float3 pal0 = (sLip < 0.998) ? g_t5.SampleLevel(g_samp_lin, float2(bx, 0.5 / 12.0), 0.0).rgb : float3(0.0, 0.0, 0.0);
        float3 pal1 = (sLip > 0.002 && s1 < 0.998) ? g_t5.SampleLevel(g_samp_lin, float2(bx, 1.5 / 12.0), 0.0).rgb : float3(0.0, 0.0, 0.0);
        float3 pal2 = (s1 > 0.002 && s2 < 0.998) ? g_t5.SampleLevel(g_samp_lin, float2(bx, 2.5 / 12.0), 0.0).rgb : float3(0.0, 0.0, 0.0);
        float3 pal3 = (s2 > 0.002) ? g_t5.SampleLevel(g_samp_lin, float2(bx, 3.5 / 12.0), 0.0).rgb : float3(0.0, 0.0, 0.0);
        float3 pal4 = (s3 > 0.002) ? g_t5.SampleLevel(g_samp_lin, float2(bx, 4.5 / 12.0), 0.0).rgb : float3(0.0, 0.0, 0.0);
        col = lerp(lerp(lerp(lerp(pal0, pal1, sLip), pal2, s1), pal3, s2), pal4, s3);
    }
    float hgt = 4.0 - sLip - s1 - s2 - s3;

    float d1_band = (sLip * (1.0 - s1)) * (1.0 - smoothstep(1.6, 3.0, abs(depth - lerp(lipT, b1, 0.56))));
    float d2_band = (s1 * (1.0 - s2)) * (1.0 - smoothstep(1.6, 3.0, abs(depth - lerp(b1, b2, 0.5))));
    if (d1_band > 0.005 || d2_band > 0.005 || s2 > 0.002) {
        float4 mk = sample_marks(p, 320.0);
        if (d1_band > 0.005) {
            float3 pal5 = g_t5.SampleLevel(g_samp_lin, float2(bx, 5.5 / 12.0), 0.0).rgb;
            col = lerp(col, pal5, d1_band * smoothstep(0.45, 0.65, mk.a) * 0.65);
        }
        if (d2_band > 0.005) {
            float3 pal6 = g_t5.SampleLevel(g_samp_lin, float2(bx, 6.5 / 12.0), 0.0).rgb;
            col = lerp(col, pal6, d2_band * smoothstep(0.45, 0.65, mk.g) * 0.55);
        }
        if (s2 > 0.002) {
            float3 pal7 = g_t5.SampleLevel(g_samp_lin, float2(bx, 7.5 / 12.0), 0.0).rgb;
            float vein = smoothstep(0.40, 0.72, mk.b) * (0.5 + 0.5 * sin(depth * 0.032 + p.x * 0.004 + pa.a * 3.0));
            col = lerp(col, pal7, (mk.r * 0.14 + vein * 0.28) * s2);
        }
    }

    if (depth < b3 + 10.0) {
        float dq = -(sdf_read(ci, suv - float2(3.0, 5.0) * step_uv).r + wob - 1.8);
        float w2 = 2.6;
        float hq = 4.0 - smoothstep(-w2, w2, dq - lipT) - smoothstep(-w2, w2, dq - b1) - smoothstep(-w2, w2, dq - b2) - smoothstep(-w2, w2, dq - b3);
        hq *= smoothstep(-1.0, 1.5, dq);
        col *= 1.0 - 0.24 * clamp(hq - hgt, 0.0, 1.0);
    }

    float rim = 1.0 - smoothstep(0.4, 2.8, depth);
    if (rim > 0.002) {
        float facing = dot(n, float2(-0.52, -0.85));
        col = lerp(col, float3(1.0, 0.98, 0.92), rim * max(facing, 0.0) * 0.26);
    }

    col *= paper_shade(pa, pb);
    col = wake_mix(col, p, pa, pb);

    float ink_edge = 1.0 - smoothstep(0.5, 2.6, depth);
    col = lerp(col, float3(0.018, 0.008, 0.042), ink_edge * 0.85);
    return float4(col * alpha, alpha);
}

// ---- 4. WATERCOLOR POOLS ----

[shader("fragment")]
float4 fs_water(ScreenOut i) : SV_Target0 {
    float2 p = i.wp;
    float time = g_fd.state.x;
    float depth = -1e5;
    for (uint k = 0; k < g_fd.water_count && k < 8u; k++) {
        float4 w = g_fd.waters[k];
        if (p.x < w.x || p.x > w.y || p.y > w.w || p.y < w.z - 8.0) continue;
        float surf = w.z + 3.0 * sin(p.x * 0.021 + time * 1.3) + 1.8 * sin(p.x * 0.047 - time * 0.9);
        depth = max(depth, p.y - surf);
    }
    if (depth < -2.0) discard;
    if (sdf_sample(p).r < -6.0) discard;

    float4 pa = sample_paper_a(p + 300.0);
    float4 pb = sample_paper_b(p + 500.0);
    float a = smoothstep(-1.0, 1.0, depth + (pa.a - 0.5) * 1.4);
    float3 col = lerp(g_fd.water_col[0].rgb, g_fd.water_col[1].rgb, smoothstep(0.0, 500.0, depth));
    float crest = 1.0 - smoothstep(2.8, 6.2, depth);
    col = lerp(col, g_fd.water_col[2].rgb, crest * 0.92);

    float rip = sin(p.y * 0.08 + sin(p.x * 0.012 + time * 0.6) * 2.2 + time * 0.3);
    float ripm = smoothstep(0.93, 1.0, rip) * (1.0 - smoothstep(40.0, 440.0, depth));
    col = lerp(col, g_fd.water_col[2].rgb, ripm * 0.32);

    col *= paper_shade(pa, pb);
    col = wake_mix(col, p, pa, pb);
    float alpha = a * lerp(0.48, 0.64, smoothstep(0.0, 380.0, depth));
    alpha = max(alpha, a * crest * 0.92);
    return float4(col * alpha, alpha);
}

// ---- 5. INSTANCED SPRITE & UI FONT BATCH ----

struct SpriteOut {
    float4 clip  : SV_Position;
    float2 uv    : TEXCOORD0;
    float4 color : TEXCOORD1;
    float4 fx    : TEXCOORD2;
    float2 local : TEXCOORD3;
    float2 world : TEXCOORD4;
};

struct SpriteIn {
    [[vk::location(0)]] float4 world_uv : TEXCOORD0;
    [[vk::location(1)]] float4 color    : TEXCOORD1;
    [[vk::location(2)]] float4 fx       : TEXCOORD2;
};

[shader("vertex")]
SpriteOut vs_sprite(SpriteIn v) {
    SpriteOut o;
    float2 wp = v.world_uv.xy;
    if (push.u0 == 1u) {
        float2 ndc = (wp / push.view.xy) * 2.0 - 1.0;
        o.clip = float4(ndc.x, ndc.y, 0.0, 1.0);
    } else {
        float depth = push.extra.x;
        float z = 1.0 + (push.view.w - 1.0) * min(1.3, depth);
        float sc = push.view.z * z;
        float2 cam = float2(push.cam.x * depth, push.cam.y);
        float2 d = (wp - cam) * sc;
        float tilt = push.cam.w * lerp(0.45, 1.0, min(1.0, depth));
        float ct = cos(tilt), st = sin(tilt);
        float2 r = float2(ct * d.x - st * d.y, st * d.x + ct * d.y);
        o.clip = float4(r.x / (push.view.x * 0.5), r.y / (push.view.y * 0.5), 0.0, 1.0);
    }

    o.uv    = v.world_uv.zw;
    o.color = v.color;
    o.fx    = v.fx;
    o.local = float2(0.0, 0.0);
    o.world = wp;
    return o;
}

[shader("fragment")]
float4 fs_sprite(SpriteOut i) : SV_Target0 {
    float4 t = g_t7.Sample(g_samp_lin, i.uv);
    float a = t.a * i.color.a;
    if (a < 0.004) discard;

    float3 c = min(t.rgb / max(t.a, 0.015), float3(1.5, 1.5, 1.5)) * i.color.rgb;
    if (push.u0 == 0u && i.fx.x < 1.5) {
        if (i.fx.x < 0.0) {
            c = wake_mix_lite(c, i.world);
        } else {
            c = lerp(dusk_map(c), c * g_fd.tint_night.rgb, saturate(i.fx.x));
        }
    }
    if (g_fd.pad1 == 1u && push.u0 == 0u) {
        float2 du = ddx(i.uv * 2048.0);
        float2 dv = ddy(i.uv * 2048.0);
        float rho = max(dot(du, du), dot(dv, dv));
        float lod = max(0.0, 0.5 * log2(max(rho, 1e-6)));
        float3 mip_c = lod < 1.0 ? lerp(float3(0.1, 0.9, 0.3), float3(0.1, 0.8, 0.95), lod)
                     : (lod < 2.0 ? lerp(float3(0.1, 0.8, 0.95), float3(1.0, 0.82, 0.15), lod - 1.0)
                                  : lerp(float3(1.0, 0.82, 0.15), float3(1.0, 0.2, 0.45), saturate(lod - 2.0)));
        c = lerp(c, mip_c, 0.72);
    }
    c += i.fx.y;
    return float4(c * a, a);
}

// ---- 6. SOFT-BODY DAWNLINGS ----

struct BlobOut {
    float4 clip    : SV_Position;
    float2 uv      : TEXCOORD0;
    float4 g_mode  : TEXCOORD1;
    float4 col_top : TEXCOORD2;
    float4 col_bot : TEXCOORD3;
};

struct BlobIn {
    [[vk::location(0)]] float4 pos_uv  : TEXCOORD0;
    [[vk::location(1)]] float4 g_mode  : TEXCOORD1;
    [[vk::location(2)]] float4 col_top : TEXCOORD2;
    [[vk::location(3)]] float4 col_bot : TEXCOORD3;
};

[shader("vertex")]
BlobOut vs_blob(BlobIn v) {
    BlobOut o;
    float2 d = (v.pos_uv.xy - push.cam.xy) * push.cam.z;
    float ct = cos(push.cam.w), st = sin(push.cam.w);
    float2 r = float2(ct * d.x - st * d.y, st * d.x + ct * d.y);
    o.clip    = float4(r.x / (push.view.x * 0.5), r.y / (push.view.y * 0.5), 0.0, 1.0);
    o.uv      = v.pos_uv.zw;
    o.g_mode  = v.g_mode;
    o.col_top = v.col_top;
    o.col_bot = v.col_bot;
    return o;
}

[shader("fragment")]
float4 fs_blob(BlobOut i) : SV_Target0 {
    float seed = i.g_mode.w;
    if (i.col_top.w < 0.5) {
        float e = i.g_mode.z;
        float2 q = i.uv + seed * 91.0;
        float4 pa = sample_paper_a(q);
        float4 pb = sample_paper_b(q);
        float2 g = i.g_mode.xy;

        float t = g.y * 0.5 + 0.5 + (pa.a - 0.5) * 0.14;
        float3 col = lerp(i.col_top.rgb, i.col_bot.rgb, smoothstep(0.10, 0.96, t));

        float away = saturate(dot(g, float2(0.50, 0.86)) * 0.8 + 0.2);
        float rim = smoothstep(0.48, 1.0, e);
        col = lerp(col, i.col_bot.rgb * float3(0.88, 0.78, 0.92), rim * rim * away * 0.55);

        float hl = smoothstep(0.50, 0.94, dot(g, float2(-0.55, -0.83))) * (1.0 - smoothstep(0.25, 0.85, e));
        col = lerp(col, float3(1.0, 0.99, 0.96), hl * 0.24);

        if (i.col_bot.w > 0.05) {
            float pulse = 0.55 + 0.45 * sin(g_fd.state.x * 6.0 + length(g) * 5.0);
            col += float3(1.0, 0.48, 0.15) * (0.28 + 0.35 * (1.0 - e)) * pulse * i.col_bot.w;
        }
        col *= paper_shade(pa, pb);
        return float4(col, 1.0);
    } else {
        float edge = 1.0 - smoothstep(0.55, 1.0, abs(i.g_mode.z));
        return float4(i.col_top.rgb * edge, edge);
    }
}

// ---- 7. BLOOM & COMPOSITE ----

float3 sample_tex(float2 uv, float2 off, float2 tx) {
    return g_t0.SampleLevel(g_samp_lin, uv + off * tx, 0.0).rgb;
}

float3 downsample5(float2 uv, float2 tx, bool prefilter, float thresh, float knee) {
    float3 c  = sample_tex(uv, float2( 0.0,  0.0), tx);
    float3 d0 = sample_tex(uv, float2(-1.0, -1.0), tx);
    float3 d1 = sample_tex(uv, float2( 1.0, -1.0), tx);
    float3 d2 = sample_tex(uv, float2(-1.0,  1.0), tx);
    float3 d3 = sample_tex(uv, float2( 1.0,  1.0), tx);
    if (prefilter) {
        c  = mu_karis_weight(mu_bloom_threshold(c,  thresh, knee));
        d0 = mu_karis_weight(mu_bloom_threshold(d0, thresh, knee));
        d1 = mu_karis_weight(mu_bloom_threshold(d1, thresh, knee));
        d2 = mu_karis_weight(mu_bloom_threshold(d2, thresh, knee));
        d3 = mu_karis_weight(mu_bloom_threshold(d3, thresh, knee));
    }
    return c * 0.36 + (d0 + d1 + d2 + d3) * 0.16;
}

[shader("fragment")]
float4 fs_bloom_prefilter(ScreenOut i) : SV_Target0 {
    return float4(downsample5(i.uv, push.extra.xy, true, push.extra.z, push.extra.w), 1.0);
}

[shader("fragment")]
float4 fs_bloom_down(ScreenOut i) : SV_Target0 {
    return float4(downsample5(i.uv, push.extra.xy, false, 0.0, 0.0), 1.0);
}

[shader("fragment")]
float4 fs_bloom_up(ScreenOut i) : SV_Target0 {
    float2 tx = push.extra.xy;
    float3 s0 = sample_tex(i.uv, float2(-0.5, -0.5), tx);
    float3 s1 = sample_tex(i.uv, float2( 0.5, -0.5), tx);
    float3 s2 = sample_tex(i.uv, float2(-0.5,  0.5), tx);
    float3 s3 = sample_tex(i.uv, float2( 0.5,  0.5), tx);
    return float4((s0 + s1 + s2 + s3) * 0.25, 1.0);
}

[shader("fragment")]
float4 fs_composite(ScreenOut i) : SV_Target0 {
    float3 col   = g_t0.SampleLevel(g_samp_lin, i.uv, 0.0).rgb;
    float3 bloom = g_t1.SampleLevel(g_samp_lin, i.uv, 0.0).rgb;

    col += bloom * push.extra.x;
    float3 x = col * 1.02;
    col = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
    col = saturate(col);

    float2 c = i.uv - 0.5;
    float vig = smoothstep(0.9216, 0.1156, dot(c, c));
    col *= lerp(0.84, 1.0, vig);

    if (push.u2 == 0u) col = saturate(1.12 * sqrt(col) - 0.12 * col);
    return float4(col, 1.0);
}
