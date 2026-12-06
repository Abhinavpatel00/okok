// dawn_mobile.slang — Dawnlings mobile shaders (mugfx/mobile vk_mobile ABI)
#include "../../mugfx/mu_lib/mu/shaders/common.slang"
#include "../../mugfx/mu_lib/mu/shaders/post.slang"
#include "../../mugfx/mu_lib/mu/shaders/format.slang"

[[vk::binding(0, 0)]] Texture2D         g_textures[];
[[vk::binding(0, 1)]] SamplerState      g_samplers[];
[[vk::binding(0, 3)]] ByteAddressBuffer g_ssbo;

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
[[vk::binding(0, 4)]] ConstantBuffer<FrameData> g_fd;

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
    uint   u0;
    uint   u1;
    uint   u2;
    uint   u3;
};
[[vk::push_constant]] MobilePush push;

struct ScreenOut {
    float4 clip : SV_Position;
    float2 uv   : TEXCOORD0;
};

[shader("vertex")]
ScreenOut vs_screen(uint vid : SV_VertexID) {
    ScreenOut o;
    // vk_mobile uses positive-height viewport (+Y down in NDC)
    float2 uv = float2((vid << 1) & 2u, vid & 2u);
    o.uv   = uv;
    o.clip = float4(uv * 2.0 - 1.0, 0.0, 1.0);
    return o;
}

float4 sample_paper_a(float2 p) {
    return g_textures[g_fd.paper_id].SampleLevel(g_samplers[g_fd.mirror_samp], p / 210.0, 0.0);
}

float4 sample_paper_b(float2 p) {
    float2 q = float2(p.x * 0.8 + p.y * 0.6, -p.x * 0.6 + p.y * 0.8);
    return g_textures[g_fd.paper_id].SampleLevel(g_samplers[g_fd.mirror_samp], q / 620.0, 0.0);
}

float4 sample_marks(float2 p, float sz) {
    return g_textures[g_fd.marks_id].SampleLevel(g_samplers[g_fd.mirror_samp], p / sz, 0.0);
}

float3 wake_mix_lite(float3 col, float2 wp) {
    float2 wuv = float2((wp.x - g_fd.world_dim.x) / g_fd.world_dim.y, wp.y / 2688.0);
    float wk = g_textures[g_fd.wake_id].SampleLevel(g_samplers[g_fd.linear_samp], wuv, 0.0).r;
    float wv = smoothstep(0.45, 0.55, wk);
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
    float wk = g_textures[g_fd.wake_id].SampleLevel(
        g_samplers[g_fd.linear_samp], wuv, 0.0).r;
    float wn = wk + (pa.a - 0.5) * 0.08 + (pb.b - 0.5) * 0.06;
    float wv = smoothstep(0.45, 0.55, wn);
    col = lerp(dusk_map(col), col * g_fd.tint_night.rgb, wv);
    float frontier = (1.0 - smoothstep(0.0, 0.045, abs(wn - 0.5))) * smoothstep(0.26, 0.58, pa.a) * g_fd.world_dim.w;
    return lerp(col, float3(1.0, 0.96, 0.78), frontier * 0.85);
}

float2 screen_to_world(float2 uv) {
    float2 d = (uv - 0.5) * g_fd.view.xy / g_fd.cam.z;
    float ct = cos(g_fd.cam.w), st = sin(g_fd.cam.w);
    return g_fd.cam.xy + float2(ct * d.x + st * d.y, -st * d.x + ct * d.y);
}

float2 sdf_sample(float2 wp) {
    float lx = wp.x - g_fd.world_dim.x;
    int ci = clamp(int(floor(lx / 1024.0)), 0, 3);
    float chunk_x = lx - float(ci) * 1024.0 + 32.0;
    float2 uv = (float2(chunk_x, wp.y) / g_fd.world_dim.z + 0.5) / g_fd.grid_dim.xy;
    SamplerState ls = g_samplers[g_fd.linear_samp];
    if (ci == 0) return g_textures[g_fd.sdf_id0].SampleLevel(ls, uv, 0.0).rg;
    if (ci == 1) return g_textures[g_fd.sdf_id1].SampleLevel(ls, uv, 0.0).rg;
    if (ci == 2) return g_textures[g_fd.sdf_id2].SampleLevel(ls, uv, 0.0).rg;
    return g_textures[g_fd.sdf_id3].SampleLevel(ls, uv, 0.0).rg;
}

// ---- 1. SKY & PARALLAX WATERCOLOR HILLS ----

[shader("fragment")]
float4 fs_sky(ScreenOut i) : SV_Target0 {
    float2 view_half = g_fd.view.xy * 0.5 / g_fd.view.z;
    float2 s = (i.uv - 0.5) * g_fd.view.xy / g_fd.view.z;
    if (sdf_sample(screen_to_world(i.uv)).r < -12.0) return float4(0.0, 0.0, 0.0, 1.0);
    float time = g_fd.state.x;
    float dawn = g_fd.state.y;
    float aurora = g_fd.state.z;
    float zoom = g_fd.state.w;

    float X[4];
    float Y[4];
    float Ed[4];
    int top = -1;
    for (int k = 3; k >= 0; k--) {
        float par = g_fd.hills_base[k].z;
        float zf = 1.0 + (zoom - 1.0) * min(1.0, par * 1.6);
        float2 q = s / zf;
        X[k] = q.x + (g_fd.cam.x + g_fd.hills_base[0].w) * par;
        Y[k] = q.y + (g_fd.cam.y - g_fd.view.w) * par * 0.55;
        float hy = g_fd.hills_base[k].x - g_fd.hills_base[k].y * (
            0.6 * sin(X[k] * g_fd.hills_f[k].x + g_fd.hills_f[k].y) +
            0.4 * sin(X[k] * g_fd.hills_f[k].z + g_fd.hills_f[k].w)
        );
        Ed[k] = Y[k] - hy;
        if (Ed[k] > 8.0) { top = k; break; }
    }

    float3 col;
    if (top < 0) {
        float2 sp = s + float2(g_fd.cam.x + g_fd.hills_base[0].w, g_fd.cam.y) * 0.02;
        float4 pa = sample_paper_a(sp);
        float4 pb = sample_paper_b(sp);
        float t = (s.y + view_half.y) / (2.0 * view_half.y);
        float td = t + (pa.a - 0.5) * 0.07 + (pb.b - 0.5) * 0.09;
        col = lerp(g_fd.sky_top.rgb, g_fd.sky_mid.rgb, smoothstep(0.05, 0.58, td));
        col = lerp(col, g_fd.sky_hor.rgb, smoothstep(0.50, 0.98, td));
        float tooth = smoothstep(0.28, 0.62, pa.a);

        float night = 1.0 - smoothstep(0.14, 0.48, dawn);
        if (aurora > 0.01) {
            float aur = (1.0 - smoothstep(0.28, 0.64, dawn)) * aurora;
            float ax = (s.x + (g_fd.cam.x + g_fd.hills_base[0].w) * 0.02) * 0.0032 + time * 0.03;
            for (int a = 0; a < 3; a++) {
                float fa = float(a);
                float yc = -view_half.y * (0.56 - 0.16 * fa) + sin(ax * (1.3 + fa * 0.7) + fa * 2.1) * 34.0;
                float band = smoothstep(82.0, 0.0, abs(s.y - yc + 24.0)) * smoothstep(-58.0, 10.0, s.y - yc + 58.0);
                float rays = 0.60 + 0.40 * sin(s.x * 0.04 + fa * 2.7 + sin(s.y * 0.02 + time * 0.4) * 2.0);
                float3 ac = lerp(float3(0.35, 0.88, 0.68), float3(0.72, 0.48, 0.94), fa * 0.5);
                col = lerp(col, ac, band * rays * (0.5 + 0.5 * tooth) * 0.46 * aur);
            }
        }

        if (night > 0.001) {
            float2 gp = (s + float2(g_fd.cam.x + g_fd.hills_base[0].w, g_fd.cam.y) * 0.012) / 96.0;
            float2 id = floor(gp);
            float2 f  = frac(gp) - 0.5;
            float3 p3 = frac(float3(id.xyx) * 0.1031);
            p3 += dot(p3, p3.yzx + 33.33);
            float h   = frac((p3.x + p3.y) * p3.z);
            float2 off = frac(float2(p3.y * 1.7 + 0.13, p3.z * 2.3 + 0.29)) - 0.5;
            float2 q = (f - off * 0.7) * 96.0;
            float sz = 1.1 + 2.1 * h * h;
            float tw = 0.65 + 0.35 * sin(time * (0.9 + h * 1.5) + h * 37.0);
            float star = (1.0 - smoothstep(sz * 0.45, sz, length(q)));
            float keep = step(0.54, h) * (1.0 - smoothstep(-view_half.y * 0.15, view_half.y * 0.45, s.y));
            col = lerp(col, float3(1.0, 0.96, 0.86), saturate(star) * keep * tw * night);

            float2 mp = s - float2(-view_half.x * 0.50, lerp(-view_half.y * 0.48, -view_half.y * 1.45, smoothstep(0.05, 0.52, dawn)));
            float mr = length(mp) + (pb.b - 0.5) * 2.2;
            float moon = 1.0 - smoothstep(-0.9, 0.9, mr - 44.0);
            float halo = exp(-max(mr - 44.0, 0.0) * 0.032) * 0.18;
            col += float3(0.84, 0.80, 0.96) * halo * night;
            float3 mc = float3(0.95, 0.92, 0.98) * (1.0 + (pa.r - 0.5) * 0.10);
            mc = lerp(mc, float3(0.80, 0.76, 0.90), (1.0 - smoothstep(6.0, 9.0, length(mp - float2(-11.0, -7.0)))) * 0.65);
            mc = lerp(mc, float3(0.80, 0.76, 0.90), (1.0 - smoothstep(4.0, 5.5, length(mp - float2(13.0, 9.0)))) * 0.65);
            col = lerp(col, mc, moon * night);
        }

        float day = smoothstep(0.16, 0.52, dawn);
        if (day > 0.001) {
            float2 c = float2(view_half.x * 0.34, lerp(view_half.y * 0.95, -view_half.y * 0.42, smoothstep(0.16, 0.98, dawn)));
            float2 v = s - c;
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
        col *= paper_shade(pa, pb);
    } else {
        float2 lp = float2(X[top], Y[top]) + float(top) * 517.0;
        float4 la = sample_paper_a(lp);
        float edge = Ed[top] + (la.g - 0.5) * 4.2 + (la.a - 0.5) * 1.8;
        float3 c = g_fd.hills_col[top].rgb;
        float crest = 1.0 - smoothstep(0.0, 72.0, edge + (la.a - 0.5) * 40.0);
        c = lerp(c, c * 1.10 + 0.05, crest * 0.68);
        c = lerp(c, c * 0.90, smoothstep(70.0, 280.0, edge) * 0.55);
        col = c * paper_shade(la, la);
    }

    for (int k = top + 1; k < 4; k++) {
        if (Ed[k] < -12.0) continue;
        float hy_sh = g_fd.hills_base[k].x - g_fd.hills_base[k].y * (
            0.6 * sin((X[k] - 5.0) * g_fd.hills_f[k].x + g_fd.hills_f[k].y) +
            0.4 * sin((X[k] - 5.0) * g_fd.hills_f[k].z + g_fd.hills_f[k].w)
        );
        float shd = (1.0 - smoothstep(0.0, 12.0, hy_sh - (Y[k] - 9.0))) * 0.16;
        if (Ed[k] < -9.0) { col *= 1.0 - shd; continue; }
        float2 lp = float2(X[k], Y[k]) + float(k) * 517.0;
        float4 la = sample_paper_a(lp);
        float edge = Ed[k] + (la.g - 0.5) * 4.2 + (la.a - 0.5) * 1.8;
        float inside = smoothstep(-0.9, 0.9, edge);
        col *= 1.0 - shd * (1.0 - inside);
        float3 c = g_fd.hills_col[k].rgb;
        float crest = 1.0 - smoothstep(0.0, 72.0, edge + (la.a - 0.5) * 40.0);
        c = lerp(c, c * 1.10 + 0.05, crest * 0.68);
        c = lerp(c, c * 0.90, smoothstep(70.0, 280.0, edge) * 0.55);
        col = lerp(col, c * paper_shade(la, la), inside);
    }

    return float4(col, 1.0);
}

// ---- 2. CAVERN BACKDROP ----

[shader("fragment")]
float4 fs_back(ScreenOut i) : SV_Target0 {
    float2 p = screen_to_world(i.uv);
    float2 sd = sdf_sample(p);
    float dW = sd.r, dB = sd.g;
    if (dW < -7.0 || (dW > 22.0 && dB > 7.0)) discard;

    float shW = smoothstep(7.0, -6.0, sdf_sample(p - float2(7.0, 11.0)).r);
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
    SamplerState ls = g_samplers[g_fd.linear_samp];
    Texture2D pal = g_textures[g_fd.pal_id];
    float3 b_rim  = pal.SampleLevel(ls, float2(bx, 8.5 / 12.0), 0.0).rgb;
    float3 b_deep = pal.SampleLevel(ls, float2(bx, 9.5 / 12.0), 0.0).rgb;
    float3 b_mark = pal.SampleLevel(ls, float2(bx, 10.5 / 12.0), 0.0).rgb;

    float3 col = lerp(b_rim, b_deep, sr);
    float4 mk = sample_marks(p + 400.0, 380.0);
    col = lerp(col, b_mark, mk.b * 0.42 * sr);
    col *= 1.0 - 0.36 * shW;
    col *= paper_shade(pa, pb);
    col = wake_mix(col, p, pa, pb);
    return float4(col * alpha, alpha);
}

// ---- 3. TERRAIN ----

[shader("fragment")]
float4 fs_terrain(ScreenOut i) : SV_Target0 {
    float2 p = screen_to_world(i.uv);
    float d0 = sdf_sample(p).r;
    if (d0 > 10.0) discard;

    float4 pa = sample_paper_a(p);
    float4 pb = sample_paper_b(p);
    float wob = (pb.b - 0.5) * 3.8 + (pa.a - 0.5) * 1.5;
    float d = d0 + wob - 1.8;
    float aa = max(g_fd.grid_dim.z * 0.95, 0.7);
    float alpha = smoothstep(aa, -aa, d);
    if (alpha <= 0.002) discard;

    float bx = saturate((p.x - g_fd.world_dim.x) / g_fd.world_dim.y);
    SamplerState ls = g_samplers[g_fd.linear_samp];
    Texture2D pal = g_textures[g_fd.pal_id];

    /* Fast path for deep solid rock (d < -125): skip SDF gradients, shadow tap, & upper strata */
    if (d0 < -125.0) {
        float3 pal4 = pal.SampleLevel(ls, float2(bx, 4.5 / 12.0), 0.0).rgb;
        float3 pal7 = pal.SampleLevel(ls, float2(bx, 7.5 / 12.0), 0.0).rgb;
        float4 mk = sample_marks(p, 320.0);
        float vein = smoothstep(0.40, 0.72, mk.b) * (0.5 + 0.5 * sin(-d * 0.032 + p.x * 0.004 + pa.a * 3.0));
        float3 col = lerp(pal4, pal7, mk.r * 0.14 + vein * 0.28);
        col *= paper_shade(pa, pb);
        col = wake_mix(col, p, pa, pb);
        return float4(col * alpha, alpha);
    }

    float2 ex = float2(3.0, 0.0);
    float2 g = float2(
        sdf_sample(p + ex.xy).r - d0,
        sdf_sample(p + ex.yx).r - d0
    );
    float2 n = g / max(length(g), 1e-4);
    float up = -n.y;
    float depth = -d;

    float lipMask = smoothstep(0.18, 0.60, up);
    float scal = pow(abs(sin(p.x * g_fd.style.z + pb.b * 1.5)), 0.65);
    float lipT = lipMask * (g_fd.style.x + g_fd.style.y * scal);
    float bs = g_fd.style.w;
    float b1 = lipMask * (g_fd.style.x + g_fd.style.y * 0.4) + (28.0 + (pb.b - 0.5) * 10.0) * bs;
    float b2 = b1 + (34.0 + (pa.a - 0.5) * 10.0) * bs;
    float b3 = b2 + (38.0 - (pb.b - 0.5) * 12.0) * bs;

    float e = max(g_fd.grid_dim.z, 0.6);
    float sLip = smoothstep(-e, e, depth - lipT);
    float s1   = smoothstep(-e, e, depth - b1);
    float s2   = smoothstep(-e, e, depth - b2);
    float s3   = smoothstep(-e, e, depth - b3);

    float3 pal0 = pal.SampleLevel(ls, float2(bx, 0.5 / 12.0), 0.0).rgb;
    float3 pal1 = pal.SampleLevel(ls, float2(bx, 1.5 / 12.0), 0.0).rgb;
    float3 pal2 = pal.SampleLevel(ls, float2(bx, 2.5 / 12.0), 0.0).rgb;
    float3 pal3 = pal.SampleLevel(ls, float2(bx, 3.5 / 12.0), 0.0).rgb;
    float3 pal4 = pal.SampleLevel(ls, float2(bx, 4.5 / 12.0), 0.0).rgb;

    float3 col = lerp(pal0, pal1, sLip);
    col = lerp(col, pal2, s1);
    col = lerp(col, pal3, s2);
    col = lerp(col, pal4, s3);
    float hgt = 4.0 - sLip - s1 - s2 - s3;

    float4 mk = sample_marks(p, 320.0);
    float3 pal5 = pal.SampleLevel(ls, float2(bx, 5.5 / 12.0), 0.0).rgb;
    float3 pal6 = pal.SampleLevel(ls, float2(bx, 6.5 / 12.0), 0.0).rgb;
    float3 pal7 = pal.SampleLevel(ls, float2(bx, 7.5 / 12.0), 0.0).rgb;

    float dash1 = (1.0 - smoothstep(1.6, 3.0, abs(depth - lerp(lipT, b1, 0.56)))) * smoothstep(0.45, 0.65, mk.a);
    float dash2 = (1.0 - smoothstep(1.6, 3.0, abs(depth - lerp(b1, b2, 0.5)))) * smoothstep(0.45, 0.65, mk.g);
    col = lerp(col, pal5, dash1 * 0.65 * sLip * (1.0 - s1));
    col = lerp(col, pal6, dash2 * 0.55 * s1 * (1.0 - s2));
    float vein = smoothstep(0.40, 0.72, mk.b) * (0.5 + 0.5 * sin(depth * 0.032 + p.x * 0.004 + pa.a * 3.0));
    col = lerp(col, pal7, (mk.r * 0.14 + vein * 0.28) * s2);

    float2 S = float2(3.0, 5.0);
    float dq = -(sdf_sample(p - S).r + wob - 1.8);
    float w2 = 2.6;
    float hq = 4.0 - smoothstep(-w2, w2, dq - lipT) - smoothstep(-w2, w2, dq - b1) - smoothstep(-w2, w2, dq - b2) - smoothstep(-w2, w2, dq - b3);
    hq *= smoothstep(-1.0, 1.5, dq);
    col *= 1.0 - 0.24 * clamp(hq - hgt, 0.0, 1.0);

    float rim = 1.0 - smoothstep(0.4, 2.8, depth);
    float facing = dot(n, float2(-0.52, -0.85));
    col = lerp(col, float3(1.0, 0.98, 0.92), rim * max(facing, 0.0) * 0.26);

    col *= paper_shade(pa, pb);
    col = wake_mix(col, p, pa, pb);

    float ink_edge = 1.0 - smoothstep(0.5, 2.6, depth);
    col = lerp(col, float3(0.018, 0.008, 0.042), ink_edge * 0.85);
    return float4(col * alpha, alpha);
}

// ---- 4. WATERCOLOR POOLS ----

[shader("fragment")]
float4 fs_water(ScreenOut i) : SV_Target0 {
    float2 p = screen_to_world(i.uv);
    float time = g_fd.state.x;
    float depth = -1e5;
    for (uint k = 0; k < g_fd.water_count && k < 8u; k++) {
        float4 w = g_fd.waters[k];
        if (p.x < w.x || p.x > w.y || p.y > w.w) continue;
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

[shader("vertex")]
SpriteOut vs_sprite(uint vid : SV_VertexID, uint iid : SV_InstanceID) {
    SpriteOut o;
    SpriteRec inst = g_ssbo.Load<SpriteRec>(push.u2 + iid * 80u);

    float2 corner = float2((vid & 1u) != 0u ? 1.0 : 0.0, (vid & 2u) != 0u ? 1.0 : 0.0);
    if (vid == 3u) corner = float2(1.0, 0.0);
    if (vid == 4u) corner = float2(1.0, 1.0);
    if (vid == 5u) corner = float2(0.0, 1.0);

    float2 l = (corner - inst.anchor_rot.xy) * inst.pos_size.zw;
    l.x += inst.anchor_rot.w * (-l.y);
    float cs = cos(inst.anchor_rot.z), sn = sin(inst.anchor_rot.z);
    float2 wp = inst.pos_size.xy + float2(cs * l.x - sn * l.y, sn * l.x + cs * l.y);

    if (push.u0 == 1u) {
        float2 ndc = (wp / g_fd.view.xy) * 2.0 - 1.0;
        o.clip = float4(ndc.x, ndc.y, 0.0, 1.0);
    } else {
        float depth = push.extra.x;
        float z = 1.0 + (g_fd.state.w - 1.0) * min(1.3, depth);
        float sc = g_fd.view.z * z;
        float2 cam = float2(g_fd.cam.x * depth, g_fd.cam.y);
        float2 d = (wp - cam) * sc;
        float tilt = g_fd.cam.w * lerp(0.45, 1.0, min(1.0, depth));
        float ct = cos(tilt), st = sin(tilt);
        float2 r = float2(ct * d.x - st * d.y, st * d.x + ct * d.y);
        o.clip = float4(r.x / (g_fd.view.x * 0.5), r.y / (g_fd.view.y * 0.5), 0.0, 1.0);
    }

    o.uv    = lerp(inst.uv.xy, inst.uv.zw, corner);
    o.color = inst.color;
    o.fx    = inst.fx;
    o.local = l;
    o.world = wp;
    return o;
}

[shader("fragment")]
float4 fs_sprite(SpriteOut i) : SV_Target0 {
    // Dynamically uniform texture selection per draw call (u1 = 1 -> font_id, else atlas_id)
    uint tid = select(push.u1 == 1u, g_fd.font_id, g_fd.atlas_id);
    float4 t = g_textures[tid].Sample(g_samplers[g_fd.linear_samp], i.uv);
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

[shader("vertex")]
BlobOut vs_blob(uint vid : SV_VertexID) {
    BlobOut o;
    BlobVert v = g_ssbo.Load<BlobVert>(vid * 64u);
    float2 d = (v.pos_uv.xy - g_fd.cam.xy) * g_fd.cam.z;
    float ct = cos(g_fd.cam.w), st = sin(g_fd.cam.w);
    float2 r = float2(ct * d.x - st * d.y, st * d.x + ct * d.y);

    o.clip    = float4(r.x / (g_fd.view.x * 0.5), r.y / (g_fd.view.y * 0.5), 0.0, 1.0);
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

float3 sample_tex(uint tid, uint sid, float2 uv, float2 off, float2 tx) {
    return g_textures[tid].SampleLevel(g_samplers[sid], uv + off * tx, 0.0).rgb;
}

float3 downsample5(uint tid, uint sid, float2 uv, float2 tx, bool prefilter, float thresh, float knee) {
    float3 c  = sample_tex(tid, sid, uv, float2( 0.0,  0.0), tx);
    float3 d0 = sample_tex(tid, sid, uv, float2(-1.0, -1.0), tx);
    float3 d1 = sample_tex(tid, sid, uv, float2( 1.0, -1.0), tx);
    float3 d2 = sample_tex(tid, sid, uv, float2(-1.0,  1.0), tx);
    float3 d3 = sample_tex(tid, sid, uv, float2( 1.0,  1.0), tx);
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
    return float4(downsample5(push.u0, push.u1, i.uv, push.extra.xy, true, push.extra.z, push.extra.w), 1.0);
}

[shader("fragment")]
float4 fs_bloom_down(ScreenOut i) : SV_Target0 {
    return float4(downsample5(push.u0, push.u1, i.uv, push.extra.xy, false, 0.0, 0.0), 1.0);
}

[shader("fragment")]
float4 fs_bloom_up(ScreenOut i) : SV_Target0 {
    float2 tx = push.extra.xy;
    uint tid = push.u0, sid = push.u1;
    float3 s0 = sample_tex(tid, sid, i.uv, float2(-0.5, -0.5), tx);
    float3 s1 = sample_tex(tid, sid, i.uv, float2( 0.5, -0.5), tx);
    float3 s2 = sample_tex(tid, sid, i.uv, float2(-0.5,  0.5), tx);
    float3 s3 = sample_tex(tid, sid, i.uv, float2( 0.5,  0.5), tx);
    return float4((s0 + s1 + s2 + s3) * 0.25, 1.0);
}

[shader("fragment")]
float4 fs_composite(ScreenOut i) : SV_Target0 {
    SamplerState ls = g_samplers[g_fd.linear_samp];
    float3 col   = g_textures[push.u0].SampleLevel(ls, i.uv, 0.0).rgb;
    float3 bloom = g_textures[push.u1].SampleLevel(ls, i.uv, 0.0).rgb;

    col += bloom * push.extra.x;
    float3 x = col * 1.02;
    col = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
    col = saturate(col);

    float2 c = i.uv - 0.5;
    float vig = smoothstep(0.96, 0.34, length(c));
    col *= lerp(0.84, 1.0, vig);

    if (push.u2 == 0u) col = mu_linear_to_srgb(col);
    return float4(col, 1.0);
}
