#include "dawn.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mu/mu_macros.h"

static float smin_f(float a, float b, float k) {
    float h = MU_CLAMP(0.5f + 0.5f * (b - a) / k, 0.0f, 1.0f);
    return b + (a - b) * h - k * h * (1.0f - h);
}

static float smax_f(float a, float b, float k) {
    return -smin_f(-a, -b, k);
}

static uint16_t f32_to_f16(float f) {
    uint32_t x;
    memcpy(&x, &f, 4);
    uint32_t sign = (x >> 16) & 0x8000u;
    int32_t  exp  = (int32_t)((x >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = x & 0x007FFFFFu;
    if (exp <= 0) {
        if (exp < -10) return (uint16_t)sign;
        mant = (mant | 0x00800000u) >> (1 - exp);
        return (uint16_t)(sign | (mant >> 13));
    }
    if (exp >= 31) return (uint16_t)(sign | 0x7C00u);
    return (uint16_t)(sign | ((uint32_t)exp << 10) | (mant >> 13));
}

static float linear_to_srgb_f(float c) {
    c = MU_CLAMP(c, 0.0f, 1.0f);
    return c <= 0.0031308f ? c * 12.92f : 1.055f * powf(c, 1.0f / 2.4f) - 0.055f;
}

void world_init(World *w, const LevelTheme *th) {
    memset(w, 0, sizeof *w);
    w->theme    = *th;
    w->W        = th->w;
    w->H        = th->h;
    w->cell     = th->cell;
    w->inv_cell = 1.0f / th->cell;
    w->nx       = (uint32_t)(th->w / th->cell + 0.5f) + 1u;
    w->ny       = (uint32_t)(th->h / th->cell + 0.5f) + 1u;
    w->n        = w->nx * w->ny;

    w->wall      = malloc(w->n * sizeof(float));
    w->back      = malloc(w->n * sizeof(float));
    w->heights   = malloc(w->nx * sizeof(float));
    w->sdf_rg16f = malloc(w->n * 2u * sizeof(uint16_t));
    w->pal_rgba  = malloc(256u * 12u * 4u);

    w->wake_cell = 16u;
    w->wake_w    = (uint32_t)ceilf(w->W / (float)w->wake_cell);
    w->wake_h    = (uint32_t)ceilf(w->H / (float)w->wake_cell);
    w->wake      = calloc(w->wake_w * w->wake_h, 1u);

    for (uint32_t i = 0; i < w->n; i++) {
        w->wall[i] = 1e6f;
        w->back[i] = 1e6f;
    }
}

void world_free(Gpu *g, World *w) {
    if (HANDLE_VALID(w->sdf_tex))  image_destroy(g, w->sdf_tex);
    if (HANDLE_VALID(w->pal_tex))  image_destroy(g, w->pal_tex);
    if (HANDLE_VALID(w->wake_tex)) image_destroy(g, w->wake_tex);
    free(w->wall);
    free(w->back);
    free(w->heights);
    free(w->sdf_rg16f);
    free(w->pal_rgba);
    free(w->wake);
    memset(w, 0, sizeof *w);
}

void world_ground(World *w, const float (*pts)[2], uint32_t count, float smooth_r) {
    uint32_t nx = w->nx, ny = w->ny;
    float cell = w->cell;
    float *h = malloc(nx * sizeof(float));
    float *tmp = malloc(nx * sizeof(float));

    uint32_t k = 0;
    for (uint32_t i = 0; i < nx; i++) {
        float x = (float)i * cell;
        while (k + 2 < count && x > pts[k + 1][0]) k++;
        float dx = MU_MAX(1e-5f, pts[k + 1][0] - pts[k][0]);
        float t  = MU_CLAMP((x - pts[k][0]) / dx, 0.0f, 1.0f);
        h[i] = pts[k][1] + (pts[k + 1][1] - pts[k][1]) * t;
    }

    int rad = MU_MAX(1, (int)(smooth_r / cell + 0.5f));
    for (int pass = 0; pass < 3; pass++) {
        for (uint32_t i = 0; i < nx; i++) {
            float acc = 0.0f;
            for (int o = -rad; o <= rad; o++) {
                int idx = (int)i + o;
                if (idx < 0) idx = 0;
                if (idx >= (int)nx) idx = (int)nx - 1;
                acc += h[idx];
            }
            tmp[i] = acc / (float)(2 * rad + 1);
        }
        memcpy(h, tmp, nx * sizeof(float));
    }
    memcpy(w->heights, h, nx * sizeof(float));
    free(h);
    free(tmp);

    for (uint32_t i = 0; i < nx; i++) {
        uint32_t il = i > 0 ? i - 1 : 0;
        uint32_t ir = i + 1 < nx ? i + 1 : nx - 1;
        float sl = (w->heights[ir] - w->heights[il]) / (2.0f * cell);
        float cs = 1.0f / sqrtf(1.0f + sl * sl);
        for (uint32_t j = 0; j < ny; j++) {
            float f = (w->heights[i] - (float)j * cell) * cs;
            uint32_t idx = j * nx + i;
            w->wall[idx] = f;
            w->back[idx] = f;
        }
    }
}

static void eval_tube(const World *w, const float (*pts)[3], uint32_t count, float k_pad, bool carve, bool open, float k) {
    // Subdivide polyline smoothly by Catmull-Rom or linear segments
    float sub[512][3];
    uint32_t sub_n = 0;
    if (count == 1) {
        sub[0][0] = pts[0][0]; sub[0][1] = pts[0][1]; sub[0][2] = pts[0][2];
        sub_n = 1;
    } else {
        for (uint32_t i = 0; i + 1 < count; i++) {
            const float *p0 = pts[i > 0 ? i - 1 : 0];
            const float *p1 = pts[i];
            const float *p2 = pts[i + 1];
            const float *p3 = pts[i + 2 < count ? i + 2 : count - 1];
            float seg_len = hypotf(p2[0] - p1[0], p2[1] - p1[1]);
            int steps = MU_CLAMP((int)(seg_len / 18.0f) + 1, 1, 16);
            for (int s = 0; s < steps && sub_n < 510; s++) {
                float t = (float)s / (float)steps;
                float t2 = t * t, t3 = t2 * t;
                for (int c = 0; c < 3; c++) {
                    sub[sub_n][c] = 0.5f * ((2.0f * p1[c]) + (-p0[c] + p2[c]) * t +
                        (2.0f * p0[c] - 5.0f * p1[c] + 4.0f * p2[c] - p3[c]) * t2 +
                        (-p0[c] + 3.0f * p1[c] - 3.0f * p2[c] + p3[c]) * t3);
                }
                sub_n++;
            }
        }
        sub[sub_n][0] = pts[count - 1][0];
        sub[sub_n][1] = pts[count - 1][1];
        sub[sub_n][2] = pts[count - 1][2];
        sub_n++;
    }

    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (uint32_t s = 0; s < sub_n; s++) {
        x0 = MU_MIN(x0, sub[s][0] - sub[s][2]); x1 = MU_MAX(x1, sub[s][0] + sub[s][2]);
        y0 = MU_MIN(y0, sub[s][1] - sub[s][2]); y1 = MU_MAX(y1, sub[s][1] + sub[s][2]);
    }
    float margin = k_pad + 14.0f;
    int i0 = MU_CLAMP((int)floorf((x0 - margin) * w->inv_cell), 0, (int)w->nx - 1);
    int i1 = MU_CLAMP((int)ceilf((x1 + margin) * w->inv_cell), 0, (int)w->nx - 1);
    int j0 = MU_CLAMP((int)floorf((y0 - margin) * w->inv_cell), 0, (int)w->ny - 1);
    int j1 = MU_CLAMP((int)ceilf((y1 + margin) * w->inv_cell), 0, (int)w->ny - 1);

    for (int j = j0; j <= j1; j++) {
        float py = (float)j * w->cell;
        for (int i = i0; i <= i1; i++) {
            float px = (float)i * w->cell;
            float best = 1e6f;
            if (sub_n == 1) {
                best = hypotf(px - sub[0][0], py - sub[0][1]) - sub[0][2];
            } else {
                for (uint32_t s = 0; s + 1 < sub_n; s++) {
                    float ax = sub[s][0], ay = sub[s][1], ra = sub[s][2];
                    float dx = sub[s + 1][0] - ax, dy = sub[s + 1][1] - ay, rb = sub[s + 1][2];
                    float l2 = dx * dx + dy * dy;
                    float t = l2 > 1e-6f ? MU_CLAMP(((px - ax) * dx + (py - ay) * dy) / l2, 0.0f, 1.0f) : 0.0f;
                    float d = hypotf(px - (ax + dx * t), py - (ay + dy * t)) - (ra + (rb - ra) * t);
                    if (d < best) best = d;
                }
            }
            if (best > k + 12.0f) continue;
            uint32_t idx = (uint32_t)j * w->nx + (uint32_t)i;
            if (carve) {
                w->wall[idx] = smax_f(w->wall[idx], -best, k);
                if (open) w->back[idx] = smax_f(w->back[idx], -best, k);
            } else {
                w->wall[idx] = smin_f(w->wall[idx], best, k);
                w->back[idx] = smin_f(w->back[idx], best, k);
            }
        }
    }
}

void world_add_tube(World *w, const float (*pts)[3], uint32_t count, float k) {
    eval_tube(w, pts, count, k, false, false, k);
}

void world_carve_tube(World *w, const float (*pts)[3], uint32_t count, float k, bool open) {
    eval_tube(w, pts, count, k, true, open, k);
}

void world_finalize(Gpu *g, World *w) {
    // Pack RG16F SDF texture
    for (uint32_t i = 0; i < w->n; i++) {
        w->sdf_rg16f[i * 2 + 0] = f32_to_f16(w->wall[i]);
        w->sdf_rg16f[i * 2 + 1] = f32_to_f16(w->back[i]);
    }
    w->sdf_tex = image_create(g, &(ImageDesc){
        .name   = "sdf",
        .width  = w->nx,
        .height = w->ny,
        .format = FMT_RG16F,
        .usage  = IMG_SAMPLED | IMG_XFER_DST,
    });

    // Build 256x12 palette texture (linear RGB stored as sRGB/RGBA8 or linear; shader samples linear RGB)
    const LevelTheme *th = &w->theme;
    for (uint32_t i = 0; i < 256u; i++) {
        float x = ((float)i + 0.5f) / 256.0f * w->W;
        uint32_t k = 0;
        while (k + 2 < th->biome_count && x > th->biomes[k + 1].x) k++;
        const BiomeStop *A = &th->biomes[k];
        const BiomeStop *B = &th->biomes[MU_MIN(k + 1, th->biome_count - 1)];
        float t = (B->x > A->x) ? MU_CLAMP((x - A->x) / (B->x - A->x), 0.0f, 1.0f) : 0.0f;
        t = t * t * (3.0f - 2.0f * t);
        for (uint32_t r = 0; r < 12u; r++) {
            uint32_t o = (r * 256u + i) * 4u;
            for (int c = 0; c < 3; c++) {
                float v = A->roles[r][c] + (B->roles[r][c] - A->roles[r][c]) * t;
                w->pal_rgba[o + (uint32_t)c] = (uint8_t)MU_CLAMP((int)(linear_to_srgb_f(v) * 255.0f + 0.5f), 0, 255);
            }
            w->pal_rgba[o + 3u] = 255u;
        }
    }
    w->pal_tex = image_create(g, &(ImageDesc){
        .name   = "palette",
        .width  = 256u,
        .height = 12u,
        .format = FMT_RGBA8_SRGB,
        .usage  = IMG_SAMPLED | IMG_XFER_DST,
    });

    w->wake_tex = image_create(g, &(ImageDesc){
        .name   = "wake",
        .width  = w->wake_w,
        .height = w->wake_h,
        .format = FMT_R8_UNORM,
        .usage  = IMG_SAMPLED | IMG_XFER_DST,
    });

    Upload *u = dawn_upload_begin(g);
    dawn_upload_image(u, SUB(w->sdf_tex),  w->sdf_rg16f, w->n * 4u);
    dawn_upload_image(u, SUB(w->pal_tex),  w->pal_rgba,  256u * 12u * 4u);
    dawn_upload_image(u, SUB(w->wake_tex), w->wake,      w->wake_w * w->wake_h);
    dawn_upload_end(g, u);
    w->wake_dirty = false;
}

void world_upload_wake(Gpu *g, World *w) {
    if (!w->wake_dirty) return;
    Upload *u = dawn_upload_begin(g);
    dawn_upload_image(u, SUB(w->wake_tex), w->wake, w->wake_w * w->wake_h);
    dawn_upload_end(g, u);
    w->wake_dirty = false;
}

bool world_stamp_wake(World *w, float x, float y, float r, float soft) {
    uint32_t c = w->wake_cell, W = w->wake_w, H = w->wake_h;
    int i0 = MU_CLAMP((int)floorf((x - r) / (float)c), 0, (int)W - 1);
    int i1 = MU_CLAMP((int)ceilf((x + r) / (float)c), 0, (int)W - 1);
    int j0 = MU_CLAMP((int)floorf((y - r) / (float)c), 0, (int)H - 1);
    int j1 = MU_CLAMP((int)ceilf((y + r) / (float)c), 0, (int)H - 1);
    bool changed = false;
    for (int j = j0; j <= j1; j++) {
        float dy = ((float)j + 0.5f) * (float)c - y;
        for (int i = i0; i <= i1; i++) {
            float dx = ((float)i + 0.5f) * (float)c - x;
            float d = sqrtf(dx * dx + dy * dy);
            if (d >= r) continue;
            int iv = (int)(((r - d) / soft) * 255.0f);
            uint8_t v = (uint8_t)MU_MIN(255, MU_MAX(0, iv));
            uint32_t k = (uint32_t)j * W + (uint32_t)i;
            if (v > w->wake[k]) {
                w->wake[k] = v;
                changed = true;
            }
        }
    }
    if (changed) w->wake_dirty = true;
    return changed;
}

float world_wake_at(const World *w, float x, float y) {
    int i = MU_CLAMP((int)(x / (float)w->wake_cell), 0, (int)w->wake_w - 1);
    int j = MU_CLAMP((int)(y / (float)w->wake_cell), 0, (int)w->wake_h - 1);
    return (float)w->wake[(uint32_t)j * w->wake_w + (uint32_t)i] / 255.0f;
}

float world_sdf(const World *w, float x, float y) {
    float gx = MU_CLAMP(x * w->inv_cell, 0.0f, (float)w->nx - 1.001f);
    float gy = MU_CLAMP(y * w->inv_cell, 0.0f, (float)w->ny - 1.001f);
    uint32_t i = (uint32_t)gx, j = (uint32_t)gy;
    float fx = gx - (float)i, fy = gy - (float)j;
    uint32_t o = j * w->nx + i;
    float a = w->wall[o]     + (w->wall[o + 1]         - w->wall[o])     * fx;
    float b = w->wall[o + w->nx] + (w->wall[o + w->nx + 1] - w->wall[o + w->nx]) * fx;
    return a + (b - a) * fy;
}

void world_grad(const World *w, float x, float y, float *nx, float *ny) {
    float e = 2.0f;
    float gx = world_sdf(w, x + e, y) - world_sdf(w, x - e, y);
    float gy = world_sdf(w, x, y + e) - world_sdf(w, x, y - e);
    float l = sqrtf(gx * gx + gy * gy);
    if (l > 1e-5f) { *nx = gx / l; *ny = gy / l; }
    else           { *nx = 0.0f;   *ny = -1.0f; }
}

float world_height_at(const World *w, float x) {
    float gx = MU_CLAMP(x * w->inv_cell, 0.0f, (float)w->nx - 1.001f);
    uint32_t i = (uint32_t)gx;
    float f = gx - (float)i;
    return w->heights[i] + (w->heights[i + 1] - w->heights[i]) * f;
}

float world_floor_y(const World *w, float x, float y) {
    float yy = y;
    for (int i = 0; i < 500 && world_sdf(w, x, yy) > 0.0f; i++) yy += 3.0f;
    return yy;
}

float world_ceil_y(const World *w, float x, float y) {
    float yy = y;
    for (int i = 0; i < 500 && world_sdf(w, x, yy) > 0.0f; i++) yy -= 3.0f;
    return yy;
}

bool world_in_cave(const World *w, float x, float y) {
    float gx = MU_CLAMP(x * w->inv_cell, 0.0f, (float)w->nx - 1.001f);
    float gy = MU_CLAMP(y * w->inv_cell, 0.0f, (float)w->ny - 1.001f);
    uint32_t o = (uint32_t)gy * w->nx + (uint32_t)gx;
    return w->wall[o] > 4.0f && w->back[o] < -4.0f;
}
