#include "dawn.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mu/mu_macros.h"
#include "mu/mu_noise_math.h"

static void hex_lin(const char *hex, float out[3]) {
    unsigned r = 0, g = 0, b = 0;
    if (hex[0] == '#') hex++;
    for (int i = 0; i < 6 && hex[i]; i++) {
        char c = hex[i];
        unsigned v = (c >= '0' && c <= '9') ? (unsigned)(c - '0') :
                     (c >= 'a' && c <= 'f') ? (unsigned)(c - 'a' + 10) :
                     (c >= 'A' && c <= 'F') ? (unsigned)(c - 'A' + 10) : 0u;
        if (i < 2) r = (r << 4) | v;
        else if (i < 4) g = (g << 4) | v;
        else b = (b << 4) | v;
    }
    float s[3] = { (float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f };
    for (int i = 0; i < 3; i++) {
        out[i] = s[i] <= 0.04045f ? s[i] / 12.92f : powf((s[i] + 0.055f) / 1.055f, 2.4f);
    }
}

static void make_biome(BiomeStop *b, float x, const char *hexes[12]) {
    b->x = x;
    for (int i = 0; i < 12; i++) hex_lin(hexes[i], b->roles[i]);
}

static void make_sky(SkyStop *s, const char *top, const char *mid, const char *hor, const char *sun, const char *h0, const char *h1, const char *h2, const char *h3) {
    hex_lin(top, s->top); hex_lin(mid, s->mid); hex_lin(hor, s->hor); hex_lin(sun, s->sun);
    hex_lin(h0, s->hills[0]); hex_lin(h1, s->hills[1]); hex_lin(h2, s->hills[2]); hex_lin(h3, s->hills[3]);
}

static void add_seed(Entities *e, float x, float y) {
    if (e->seed_count >= MAX_SEEDS) return;
    e->seeds[e->seed_count].x = x;
    e->seeds[e->seed_count].y = y;
    e->seeds[e->seed_count].ph = (float)e->seed_count * 1.4f;
    e->seeds[e->seed_count].taken = false;
    e->seed_count++;
    e->total_seeds++;
}

static void add_glim(Entities *e, float x, float y) {
    if (e->glim_count >= MAX_GLIMS) return;
    e->glims[e->glim_count].x = x;
    e->glims[e->glim_count].y = y;
    e->glims[e->glim_count].ph = (float)e->glim_count * 0.8f;
    e->glims[e->glim_count].taken = false;
    e->glims[e->glim_count].pull_id = 0;
    e->glims[e->glim_count].pt = 0.0f;
    e->glim_count++;
    e->total_glims++;
}

static void add_glim_ground(Entities *e, const World *w, float x0, float x1, int n, float h) {
    for (int i = 0; i < n; i++) {
        float t = n == 1 ? 0.5f : (float)i / (float)(n - 1);
        float x = x0 + (x1 - x0) * t;
        add_glim(e, x, world_height_at(w, x) - h);
    }
}

static void add_glim_arc(Entities *e, float cx, float cy, float r, float a0, float a1, int n) {
    for (int i = 0; i < n; i++) {
        float t = n == 1 ? 0.5f : (float)i / (float)(n - 1);
        float a = a0 + (a1 - a0) * t;
        add_glim(e, cx + cosf(a) * r, cy + sinf(a) * r);
    }
}

static void add_cap(Entities *e, Physics *ph, const World *w, float x, float y_opt, float ang, float power, bool jelly, float bob) {
    if (e->cap_count >= MAX_CAPS || ph->collider_count >= MAX_COLLIDERS) return;
    float y = y_opt > 0.0f ? y_opt : world_height_at(w, x);
    float nx = jelly ? 0.0f : sinf(ang);
    float ny = jelly ? -1.0f : -cosf(ang);
    uint32_t ci = ph->collider_count++;
    ph->colliders[ci] = (Collider){
        .x = jelly ? x : (x + nx * 50.0f),
        .y = jelly ? y : (y + ny * 50.0f),
        .r = jelly ? 52.0f : 70.0f,
        .bounce = power,
        .nx = nx, .ny = ny,
        .active = true,
    };
    e->caps[e->cap_count].x = x;
    e->caps[e->cap_count].y = y;
    e->caps[e->cap_count].a = ang;
    e->caps[e->cap_count].sq = 0.0f;
    e->caps[e->cap_count].sq_v = 0.0f;
    e->caps[e->cap_count].col_idx = ci;
    e->caps[e->cap_count].jelly = jelly;
    e->caps[e->cap_count].y0 = y;
    e->caps[e->cap_count].ph = (float)e->cap_count * 1.7f;
    e->caps[e->cap_count].bob = bob;
    e->cap_count++;
}

static void add_wind(Physics *ph, const float (*pts)[2], uint32_t n, float r, float speed, bool carry_all, bool bubbles) {
    if (ph->wind_count >= MAX_WINDS) return;
    WindStream *ws = &ph->winds[ph->wind_count++];
    ws->pt_count = MU_MIN(n, 48u);
    for (uint32_t i = 0; i < ws->pt_count; i++) {
        ws->pts[i][0] = pts[i][0];
        ws->pts[i][1] = pts[i][1];
    }
    ws->r = r; ws->speed = speed; ws->carry_all = carry_all; ws->bubbles = bubbles;
}

static uint32_t add_water(Physics *ph, float x0, float x1, float y, float y1) {
    if (ph->water_count >= MAX_WATERS) return 0;
    uint32_t idx = ph->water_count++;
    ph->waters[idx] = (WaterPool){ x0, x1, y, y1, y };
    return idx;
}

static void add_prickle(Entities *e, const World *w, float x, float y_opt, float r) {
    if (e->prickle_count >= MAX_PRICKLES) return;
    float y = y_opt > 0.0f ? y_opt : (world_height_at(w, x) - 28.0f);
    e->prickles[e->prickle_count].x = x;
    e->prickles[e->prickle_count].y = y;
    e->prickles[e->prickle_count].r = r;
    e->prickles[e->prickle_count].ph = (float)e->prickle_count * 2.1f;
    e->prickles[e->prickle_count].hit = 0.0f;
    e->prickle_count++;
}

static void add_shell(Entities *e, float x, float y, uint32_t pool_idx, float target_y) {
    if (e->shell_count >= MAX_SHELLS) return;
    e->shells[e->shell_count].x = x;
    e->shells[e->shell_count].y = y;
    e->shells[e->shell_count].to = target_y;
    e->shells[e->shell_count].pool_idx = pool_idx;
    e->shells[e->shell_count].open = false;
    e->shells[e->shell_count].t = 0.0f;
    e->shell_count++;
}

static void add_bloom(Entities *e, const World *w, FormKind type, float x, float y_opt) {
    if (e->bloom_count >= MAX_BLOOMS) return;
    float y = y_opt > 0.0f ? y_opt : (world_height_at(w, x) + 4.0f);
    e->blooms[e->bloom_count].x = x;
    e->blooms[e->bloom_count].y = y;
    e->blooms[e->bloom_count].cd = 0.0f;
    e->blooms[e->bloom_count].ph = (float)e->bloom_count * 2.3f;
    e->blooms[e->bloom_count].type = type;
    e->bloom_count++;
}

static void add_plug(Entities *e, Physics *ph, float x, float y_up, float y_down, float r, int need) {
    if (e->plug_count >= MAX_PLUGS || ph->collider_count >= MAX_COLLIDERS) return;
    uint32_t ci = ph->collider_count++;
    ph->colliders[ci] = (Collider){ .x = x, .y = y_up, .r = r, .active = true };
    e->plugs[e->plug_count].x = x;
    e->plugs[e->plug_count].y_up = y_up;
    e->plugs[e->plug_count].y_down = y_down;
    e->plugs[e->plug_count].y = y_up;
    e->plugs[e->plug_count].r = r;
    e->plugs[e->plug_count].need = need;
    e->plugs[e->plug_count].load = 0.0f;
    e->plugs[e->plug_count].eye = 0.0f;
    e->plugs[e->plug_count].latched = false;
    e->plugs[e->plug_count].col_idx = ci;
    e->plug_count++;
}

static void add_sign(Entities *e, const World *w, const char *kind, float x, float y_opt, float s) {
    if (e->sign_count >= MAX_SIGNS) return;
    float y = y_opt > 0.0f ? y_opt : (world_height_at(w, x) + 4.0f);
    snprintf(e->signs[e->sign_count].kind, 16, "%s", kind);
    e->signs[e->sign_count].x = x; e->signs[e->sign_count].y = y;
    e->signs[e->sign_count].s = s; e->signs[e->sign_count].seed = (float)e->sign_count * 0.37f;
    e->sign_count++;
}

static void add_secret(Entities *e, float x, float y) {
    if (e->secret_count >= MAX_SECRETS) return;
    e->secrets[e->secret_count].x = x;
    e->secrets[e->secret_count].y = y;
    e->secrets[e->secret_count].t = 0.0f;
    e->secrets[e->secret_count].found = false;
    e->secret_count++;
    e->total_secrets++;
}

static void add_thin_ice(Entities *e, Physics *ph, float x0, float x1, float y, int need) {
    if (e->sheet_count >= MAX_SHEETS) return;
    uint32_t start = ph->collider_count;
    for (float x = x0; x <= x1 + 1.0f && ph->collider_count < MAX_COLLIDERS; x += 40.0f) {
        ph->colliders[ph->collider_count++] = (Collider){ .x = x, .y = y + 60.0f, .r = 60.0f, .slick = true, .active = true };
    }
    e->sheets[e->sheet_count].x0 = x0;
    e->sheets[e->sheet_count].x1 = x1;
    e->sheets[e->sheet_count].y = y;
    e->sheets[e->sheet_count].need = need;
    e->sheets[e->sheet_count].col_start = start;
    e->sheets[e->sheet_count].col_count = ph->collider_count - start;
    e->sheets[e->sheet_count].crack = 0.0f;
    e->sheets[e->sheet_count].broken = false;
    e->sheet_count++;
}

static void add_frozen(Entities *e, Physics *ph, float x, float y) {
    if (e->frozen_count >= MAX_FROZEN || ph->collider_count >= MAX_COLLIDERS) return;
    uint32_t ci = ph->collider_count++;
    ph->colliders[ci] = (Collider){ .x = x, .y = y, .r = 38.0f, .slick = true, .active = true };
    e->frozens[e->frozen_count].x = x;
    e->frozens[e->frozen_count].y = y;
    e->frozens[e->frozen_count].hp = 2.0f;
    e->frozens[e->frozen_count].hp0 = 2.0f;
    e->frozens[e->frozen_count].hit = 0.0f;
    e->frozens[e->frozen_count].cd = 0.0f;
    e->frozens[e->frozen_count].col_idx = ci;
    e->frozens[e->frozen_count].broken = false;
    e->frozen_count++;
    e->total_seeds++;
}

static void add_decor(Entities *e, const char *spr, float x, float y, float nx, float ny, float s, float seed, bool front, bool hang) {
    if (e->decor_count >= MAX_DECOR) return;
    snprintf(e->decor[e->decor_count].spr, 32, "%s", spr);
    e->decor[e->decor_count].x = x - nx * 3.0f;
    e->decor[e->decor_count].y = y - ny * 3.0f;
    e->decor[e->decor_count].nx = nx; e->decor[e->decor_count].ny = ny;
    e->decor[e->decor_count].s = s; e->decor[e->decor_count].seed = seed;
    e->decor[e->decor_count].front = front; e->decor[e->decor_count].hang = hang;
    e->decor[e->decor_count].awake = false; e->decor[e->decor_count].wt = 0.0f;
    e->decor[e->decor_count].bend = 0.0f; e->decor[e->decor_count].bend_v = 0.0f;
    e->decor_count++;
}

static void add_bg_item(Entities *e, const char *spr, float x, float y, float s, float depth, bool fg) {
    if (e->bg_count >= MAX_BG_ITEMS) return;
    snprintf(e->bg_items[e->bg_count].spr, 32, "%s", spr);
    e->bg_items[e->bg_count].x = x; e->bg_items[e->bg_count].y = y;
    e->bg_items[e->bg_count].s = s; e->bg_items[e->bg_count].depth = depth;
    e->bg_items[e->bg_count].fg = fg;
    e->bg_count++;
}

static void scatter_flora(Entities *e, const World *w, mu_pcg32 *rng, LevelId id) {
    for (float x = 360.0f; x < w->W - 360.0f; x += 38.0f) {
        float y = world_height_at(w, x);
        float nx, ny;
        world_grad(w, x, y - 6.0f, &nx, &ny);
        if (ny > -0.70f) continue;

        uint32_t r = mu_pcg32_next_u32(rng) % 100u;
        float sc = 0.78f + (float)(mu_pcg32_next_u32(rng) % 45u) * 0.01f;
        float seed = (float)(mu_pcg32_next_u32(rng) % 1000u) * 0.001f;

        if (id == LEVEL_HUSH_HOLLOW) {
            if (r < 34u)      add_decor(e, "moss_tuft", x, y, nx, ny, sc, seed, false, false);
            else if (r < 52u) add_decor(e, "fern_tall", x, y, nx, ny, sc * 0.9f, seed, false, false);
            else if (r < 66u) add_decor(e, "fern_curl", x, y, nx, ny, sc * 0.85f, seed, false, false);
            else if (r < 76u) add_decor(e, "reed", x, y, nx, ny, sc * 0.9f, seed, false, false);
            else if (r < 86u) add_decor(e, "wildflower_rose", x, y, nx, ny, sc * 0.88f, seed, false, false);
            else if (r < 95u) add_decor(e, "wildflower_gold", x, y, nx, ny, sc * 0.86f, seed, false, false);
        } else if (id == LEVEL_SLUMBER_REEF) {
            if (r < 28u)      add_decor(e, "moss_tuft", x, y, nx, ny, sc, seed, false, false);
            else if (r < 48u) add_decor(e, "coral_branch", x, y, nx, ny, sc * 0.9f, seed, false, false);
            else if (r < 68u) add_decor(e, "kelp", x, y, nx, ny, sc * 0.95f, seed, false, false);
            else if (r < 84u) add_decor(e, "sea_fan", x, y, nx, ny, sc * 0.88f, seed, false, false);
        } else {
            if (r < 26u)      add_decor(e, "pine_snow", x, y, nx, ny, sc * 0.9f, seed, false, false);
            else if (r < 44u) add_decor(e, "moss_tuft", x, y, nx, ny, sc * 0.75f, seed, false, false);
            else if (r < 58u) add_decor(e, "crystal_cluster", x, y, nx, ny, sc * 0.82f, seed, false, false);
        }
    }

    // Layered atmospheric silhouettes cleanly rooted behind the play ridge
    for (float x = 440.0f; x < w->W - 440.0f; x += 540.0f) {
        float y = world_height_at(w, x);
        if (id == LEVEL_HUSH_HOLLOW) {
            add_decor(e, "lantern_post", x - 90.0f, y + 2.0f, 0.0f, -1.0f, 0.95f, 0.2f, false, false);
            add_bg_item(e, "fg_fern", x * 0.78f + 160.0f, y + 26.0f, 1.40f, 0.78f, false);
        } else if (id == LEVEL_SLUMBER_REEF) {
            add_bg_item(e, "fg_fern", x * 0.78f + 160.0f, y + 28.0f, 1.35f, 0.78f, false);
        } else {
            add_bg_item(e, "pine_dark", x * 0.78f + 160.0f, y + 26.0f, 1.44f, 0.78f, false);
        }
    }
    add_decor(e, "waystone", e->start_x - 120.0f, world_height_at(w, e->start_x - 120.0f) + 4.0f, 0, -1, 0.95f, 0.1f, false, false);
}

typedef enum SegKind {
    SEG_MEADOW = 0,
    SEG_BOUNCE_CLIFF,
    SEG_CAVERN_SPLIT,
    SEG_LAGOON,
    SEG_WIND_SPIRE,
    SEG_ICE_SLIDE
} SegKind;

typedef struct SegDesc {
    SegKind kind;
    float   x0, x1;
    float   y0, y1;
    float   param;
} SegDesc;

static void push_pt(float (*pts)[2], uint32_t *n, float x, float y) {
    if (*n >= MAX_GROUND_PTS) return;
    if (*n > 0 && x <= pts[*n - 1][0] + 4.0f) x = pts[*n - 1][0] + 4.0f;
    pts[*n][0] = x;
    pts[*n][1] = y;
    (*n)++;
}

void level_build_stage(uint32_t stage, uint64_t seed, LevelId start_biome,
                       World *w, Physics *ph, Entities *e, int carry_swarm) {
    memset(e, 0, sizeof *e);
    e->combo = 1;
    e->shield = 1;

    mu_pcg32 rng;
    mu_pcg32_init(&rng, seed ^ ((uint64_t)stage * 0x9E3779B97F4A7C15ULL), (uint64_t)stage * 17u + 7u);
    uint32_t nseed = (uint32_t)(seed ^ (stage * 2654435761u));

    LevelId id = (LevelId)(((uint32_t)start_biome + (stage - 1u)) % LEVEL_COUNT);
    LevelTheme th = {0};
    th.id = id;
    th.cell = 4.0f;

    uint32_t seg_count = MU_CLAMP(5u + (stage / 2u), 5u, 8u);
    float world_w = 2200.0f + (float)seg_count * 1650.0f;
    th.w = world_w;
    th.h = 3400.0f;

    if (id == LEVEL_HUSH_HOLLOW) {
        th.name = "Lantern Glade";
        th.subtitle = "Endless Moss Terraces & Whispering Caverns";
        const char *meadow[12] = {"#A7D666","#63B586","#2B827E","#1F6C74","#175668","#F6F4C4","#A4ECE2","#58C4B8","#7A2A5E","#4E1B48","#9E4882","#134B5E"};
        const char *grotto[12] = {"#8FE8C2","#A283DC","#8566C8","#6C50B2","#573F9A","#F0E4FF","#C7B2F6","#8C74D0","#4B2C74","#2F1B54","#7A58B0","#40307E"};
        const char *high[12]   = {"#FFE680","#FFB79C","#FF9486","#F2767C","#DC6074","#FFF6DC","#FFD8CC","#F5999A","#8C3A72","#5F2658","#B8649A","#B4486C"};
        const char *rise[12]   = {"#FFF6A6","#C6EC74","#99DD68","#72C962","#52B366","#FFFCDC","#DCF6A6","#84CF74","#3F6672","#2A4656","#5E8E94","#32825C"};
        make_biome(&th.biomes[0], 0.0f, meadow);
        make_biome(&th.biomes[1], world_w * 0.28f, meadow);
        make_biome(&th.biomes[2], world_w * 0.50f, grotto);
        make_biome(&th.biomes[3], world_w * 0.72f, high);
        make_biome(&th.biomes[4], world_w * 0.90f, rise);
        th.biome_count = 5;

        hex_lin("#191436", th.dusk[0]); hex_lin("#312B64", th.dusk[1]);
        hex_lin("#5F579C", th.dusk[2]); hex_lin("#C5BAE4", th.dusk[3]);
        make_sky(&th.sky_night, "#16143A", "#2D2766", "#645096", "#EAE2F8", "#362F70", "#2A245E", "#211C4E", "#19153F");
        make_sky(&th.sky_rise,  "#4E59AC", "#E89AA9", "#FFD58E", "#FFF2C4", "#C688B0", "#9E68A6", "#785096", "#5D4286");
        make_sky(&th.sky_day,   "#27BCCB", "#7FDCD2", "#FFF2CC", "#FFF6CF", "#A4E2C8", "#74D2B4", "#46BE9F", "#2BA894");
        float hb[4] = {-32,36,104,172}, ha[4] = {74,82,90,76}, hp[4] = {0.05f,0.10f,0.18f,0.30f};
        float hf[4][4] = {{0.0021f,1.3f,0.0057f,4.0f},{0.0031f,5.1f,0.0083f,0.7f},{0.0043f,2.6f,0.0117f,3.3f},{0.0052f,0.9f,0.0139f,5.2f}};
        memcpy(th.hills_base, hb, sizeof hb); memcpy(th.hills_amp, ha, sizeof ha); memcpy(th.hills_par, hp, sizeof hp); memcpy(th.hills_f, hf, sizeof hf);
        th.style[0] = 8.5f; th.style[1] = 6.0f; th.style[2] = 0.10f; th.style[3] = 1.0f;
        hex_lin("#B9C4F4", th.night_tint);
        th.aurora = (stage >= 4u) && ((mu_pcg32_next_u32(&rng) % 3u) == 0u);
    } else if (id == LEVEL_SLUMBER_REEF) {
        th.name = "Pearl Tides";
        th.subtitle = "Endless Twilight Coves & Tidal Archways";
        const char *beach[12]   = {"#FFF1C2","#FFD98A","#F9B56C","#EF9066","#DB7060","#FFFBE6","#FFE1B0","#F0907C","#7E3A72","#55275C","#A85C96","#B8553E"};
        const char *lagoon[12]  = {"#FFE9B0","#FFA6BA","#F47A9E","#DC5E94","#B64C8E","#FFF3DA","#FFD0DC","#D773A6","#3B3C8C","#262A66","#6468C0","#8E3A7A"};
        const char *gardens[12] = {"#FFF1C2","#8CE6D4","#45C9C2","#2CA9B6","#2088A8","#F4FFF4","#BDF2EA","#4FB4C8","#2E4A90","#1F3168","#5A7CC8","#176F92"};
        const char *shoal[12]   = {"#FFF6CC","#FFD490","#FFB274","#FF9272","#F27280","#FFFDEA","#FFE6BC","#F8929A","#7E3A72","#55275C","#A85C96","#C8566A"};
        make_biome(&th.biomes[0], 0.0f, beach);
        make_biome(&th.biomes[1], world_w * 0.25f, lagoon);
        make_biome(&th.biomes[2], world_w * 0.55f, gardens);
        make_biome(&th.biomes[3], world_w * 0.85f, shoal);
        th.biome_count = 4;

        hex_lin("#0B1838", th.dusk[0]); hex_lin("#1A3E6A", th.dusk[1]);
        hex_lin("#4288A4", th.dusk[2]); hex_lin("#BFE4E6", th.dusk[3]);
        make_sky(&th.sky_night, "#0B1740", "#1B3A6B", "#3F7FA0", "#E4F0FA", "#1C3662", "#162E56", "#11264A", "#0D1F3E");
        make_sky(&th.sky_rise,  "#4E6FC0", "#FF9E9E", "#FFE08A", "#FFF0C0", "#B987C4", "#8F6CB8", "#6B5AA8", "#4F4A96");
        make_sky(&th.sky_day,   "#3FA9F0", "#8FDDF2", "#FFF6D6", "#FFF8D2", "#A5E6E2", "#74D2CE", "#49BAB6", "#30A09E");
        float hb[4] = {-16,48,116,180}, ha[4] = {46,60,72,66}, hp[4] = {0.04f,0.08f,0.15f,0.27f};
        float hf[4][4] = {{0.0017f,0.4f,0.0049f,2.2f},{0.0027f,3.6f,0.0071f,1.1f},{0.0036f,5.3f,0.0103f,4.0f},{0.0047f,2.0f,0.0127f,0.3f}};
        memcpy(th.hills_base, hb, sizeof hb); memcpy(th.hills_amp, ha, sizeof ha); memcpy(th.hills_par, hp, sizeof hp); memcpy(th.hills_f, hf, sizeof hf);
        th.style[0] = 10.0f; th.style[1] = 3.0f; th.style[2] = 0.06f; th.style[3] = 1.1f;
        hex_lin("#58D6D0", th.water_col[0]); hex_lin("#2466B0", th.water_col[1]); hex_lin("#F2FFFB", th.water_col[2]);
        hex_lin("#A9C8F0", th.night_tint);
    } else {
        th.name = "Starlight Spire";
        th.subtitle = "Endless Crystal Shelves & Aurora Crests";
        th.aurora = true; th.snow = true;
        const char *snow[12]   = {"#FFFFFF","#DDEBFA","#A9C9F0","#7FA7E0","#5B86CC","#FFFFFF","#E3F0FF","#8FB4E8","#2E3478","#1B1D4E","#5A64B4","#3E5DA8"};
        const char *ice[12]    = {"#C9F6FF","#9FE6F4","#6FCDE8","#4FB0DA","#3C8FC6","#FFFFFF","#D8F8FF","#7FD0EA","#2E3478","#1B1D4E","#5A64B4","#2F6FA8"};
        const char *summit[12] = {"#FFF4F8","#FFD2DE","#FFB1C8","#F08FB2","#D672A0","#FFFFFF","#FFE4EC","#F2A0BE","#3A2C72","#221A4C","#7460B4","#B05888"};
        const char *valley[12] = {"#FFFFFF","#FFE2B8","#FFC696","#FFA98A","#F08A8E","#FFFFFF","#FFEED2","#F8A89E","#6A3A72","#46275C","#9A5C96","#C8667A"};
        make_biome(&th.biomes[0], 0.0f, snow);
        make_biome(&th.biomes[1], world_w * 0.22f, ice);
        make_biome(&th.biomes[2], world_w * 0.48f, snow);
        make_biome(&th.biomes[3], world_w * 0.70f, summit);
        make_biome(&th.biomes[4], world_w * 0.88f, valley);
        th.biome_count = 5;

        hex_lin("#141238", th.dusk[0]); hex_lin("#2A2F6E", th.dusk[1]);
        hex_lin("#5F74B8", th.dusk[2]); hex_lin("#D8E6FA", th.dusk[3]);
        make_sky(&th.sky_night, "#0E0B30", "#1C2060", "#3A4A90", "#EEF0FF", "#2A2E70", "#222564", "#1B1D56", "#151648");
        make_sky(&th.sky_rise,  "#6A5AB0", "#FF9FB0", "#FFE0A0", "#FFF2C8", "#D0A8D6", "#AC8CCA", "#8A70BA", "#6C56A6");
        make_sky(&th.sky_day,   "#5CB8F0", "#BCE4F8", "#FFF4E0", "#FFF8DA", "#EAF4FD", "#C8E0F8", "#A0C8EE", "#7EACE0");
        float hb[4] = {-42,28,96,166}, ha[4] = {110,120,104,84}, hp[4] = {0.04f,0.08f,0.15f,0.27f};
        float hf[4][4] = {{0.0031f,0.9f,0.0083f,2.7f},{0.0043f,3.9f,0.0109f,0.6f},{0.0056f,5.6f,0.0147f,3.4f},{0.0061f,1.6f,0.0171f,5.0f}};
        memcpy(th.hills_base, hb, sizeof hb); memcpy(th.hills_amp, ha, sizeof ha); memcpy(th.hills_par, hp, sizeof hp); memcpy(th.hills_f, hf, sizeof hf);
        th.style[0] = 15.0f; th.style[1] = 8.0f; th.style[2] = 0.08f; th.style[3] = 1.05f;
        hex_lin("#B4C0F6", th.night_tint);
    }

    // Set default water palette even in non-Reef biomes if procedural lagoon spawns
    if (id != LEVEL_SLUMBER_REEF) {
        hex_lin("#4ED2C8", th.water_col[0]);
        hex_lin("#1D5C96", th.water_col[1]);
        hex_lin("#ECFFF9", th.water_col[2]);
    }

    world_init(w, &th);

    // 1. Compose seamless procedural ground profile + track modular segments
    float pts[MAX_GROUND_PTS][2];
    uint32_t pt_n = 0;
    float cur_y = 1650.0f;

    push_pt(pts, &pt_n, 0.0f, 760.0f);
    push_pt(pts, &pt_n, 240.0f, 760.0f);
    push_pt(pts, &pt_n, 330.0f, cur_y);
    push_pt(pts, &pt_n, 920.0f, cur_y + 18.0f);
    cur_y += 18.0f;

    SegDesc segs[10];
    uint32_t seg_idx = 0;
    float cx = 920.0f;
    float seg_len = (world_w - 1900.0f) / (float)seg_count;

    for (uint32_t s = 0; s < seg_count; s++) {
        SegKind kind = SEG_MEADOW;
        if (s > 0) {
            uint32_t r = mu_pcg32_next_u32(&rng) % 100u;
            if (id == LEVEL_SLUMBER_REEF) {
                if (r < 36u) kind = SEG_LAGOON;
                else if (r < 58u) kind = SEG_BOUNCE_CLIFF;
                else if (r < 78u) kind = SEG_WIND_SPIRE;
                else kind = SEG_MEADOW;
            } else if (id == LEVEL_DROWSY_DRIFTS) {
                if (r < 34u) kind = SEG_ICE_SLIDE;
                else if (r < 58u) kind = SEG_WIND_SPIRE;
                else if (r < 80u) kind = SEG_CAVERN_SPLIT;
                else kind = SEG_BOUNCE_CLIFF;
            } else {
                if (r < 28u) kind = SEG_BOUNCE_CLIFF;
                else if (r < 54u) kind = SEG_CAVERN_SPLIT;
                else if (r < 74u) kind = SEG_WIND_SPIRE;
                else if (r < 88u) kind = SEG_LAGOON;
                else kind = SEG_MEADOW;
            }
        }
        float x0 = cx, x1 = cx + seg_len;
        segs[seg_idx++] = (SegDesc){ .kind = kind, .x0 = x0, .x1 = x1, .y0 = cur_y, .y1 = cur_y, .param = 0.0f };

        if (kind == SEG_MEADOW) {
            for (int k = 1; k <= 5; k++) {
                float t = (float)k / 5.0f;
                float px = x0 + (x1 - x0) * t;
                float n = mu_noise_fbm2(mu_noise_perlin2, px * 0.0012f, (float)stage * 1.3f, nseed, 3, 2.0f, 0.5f);
                cur_y = MU_CLAMP(cur_y + n * 110.0f, 1180.0f, 2240.0f);
                push_pt(pts, &pt_n, px, cur_y);
            }
        } else if (kind == SEG_BOUNCE_CLIFF) {
            float dip_y = MU_CLAMP(cur_y + 140.0f, 1280.0f, 2320.0f);
            float high_y = MU_CLAMP(dip_y - 250.0f, 980.0f, 1980.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.25f, dip_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.44f, dip_y + 12.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.50f, high_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.80f, high_y - 24.0f);
            cur_y = high_y + 40.0f;
            push_pt(pts, &pt_n, x1, cur_y);
        } else if (kind == SEG_CAVERN_SPLIT) {
            float ridge_y = MU_CLAMP(cur_y - 220.0f, 960.0f, 1780.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.16f, cur_y + 35.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.24f, ridge_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.76f, ridge_y + 20.0f);
            cur_y = ridge_y + 80.0f;
            push_pt(pts, &pt_n, x1, cur_y);
            segs[seg_idx - 1].param = cur_y;
        } else if (kind == SEG_LAGOON) {
            float rim_y = MU_CLAMP(cur_y, 1260.0f, 1940.0f);
            float bot_y = rim_y + 440.0f;
            push_pt(pts, &pt_n, x0 + seg_len * 0.12f, rim_y + 30.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.24f, bot_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.70f, bot_y + 20.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.84f, rim_y + 10.0f);
            cur_y = rim_y;
            push_pt(pts, &pt_n, x1, cur_y);
            segs[seg_idx - 1].param = rim_y + 80.0f; /* water surface y */
        } else if (kind == SEG_WIND_SPIRE) {
            float low_y = MU_CLAMP(cur_y + 180.0f, 1400.0f, 2360.0f);
            float top_y = MU_CLAMP(low_y - 420.0f, 920.0f, 1860.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.28f, low_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.56f, low_y + 16.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.64f, top_y);
            cur_y = top_y + 24.0f;
            push_pt(pts, &pt_n, x1, cur_y);
        } else { /* SEG_ICE_SLIDE */
            float top_y = MU_CLAMP(cur_y - 120.0f, 1020.0f, 1900.0f);
            float bot_y = MU_CLAMP(top_y + 340.0f, 1480.0f, 2420.0f);
            push_pt(pts, &pt_n, x0 + seg_len * 0.18f, top_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.65f, bot_y);
            push_pt(pts, &pt_n, x0 + seg_len * 0.84f, bot_y - 18.0f);
            cur_y = bot_y - 26.0f;
            push_pt(pts, &pt_n, x1, cur_y);
        }
        segs[seg_idx - 1].y1 = cur_y;
        cx = x1;
    }

    // Final Sunbud Sanctuary basin
    push_pt(pts, &pt_n, cx + 220.0f, cur_y - 10.0f);
    push_pt(pts, &pt_n, world_w - 280.0f, cur_y - 12.0f);
    push_pt(pts, &pt_n, world_w - 180.0f, 760.0f);
    push_pt(pts, &pt_n, world_w, 760.0f);
    world_ground(w, pts, pt_n, 18.0f);

    // 2. Carve subterranean split caverns AFTER ground sculpt
    for (uint32_t s = 0; s < seg_idx; s++) {
        if (segs[s].kind != SEG_CAVERN_SPLIT) continue;
        float x0 = segs[s].x0, x1 = segs[s].x1, sl = x1 - x0;
        float y_ent = segs[s].y0 + 18.0f;
        float y_deep = y_ent + 480.0f;
        float tunnel[5][3] = {
            { x0 + sl * 0.12f, y_ent, 56.0f },
            { x0 + sl * 0.28f, y_ent + 220.0f, 44.0f },
            { x0 + sl * 0.50f, y_deep, 175.0f },
            { x0 + sl * 0.72f, y_deep - 110.0f, 95.0f },
            { x0 + sl * 0.86f, segs[s].y1 - 12.0f, 108.0f }
        };
        world_carve_tube(w, tunnel, 5, 24.0f, false);
    }

    physics_init(ph, w);

    // 3. Populate interactive gameplay objects, collectibles & hazards
    e->start_x = 600.0f;
    e->start_y = world_height_at(w, 600.0f) - 34.0f;
    if (stage == 1u) {
        add_sign(e, w, "tilt", 840.0f, 0.0f, 1.0f);
    }

    for (uint32_t s = 0; s < seg_idx; s++) {
        SegDesc *sg = &segs[s];
        float sl = sg->x1 - sg->x0;

        if (sg->kind == SEG_MEADOW) {
            add_glim_ground(e, w, sg->x0 + sl * 0.15f, sg->x0 + sl * 0.55f, 6, 44.0f);
            add_seed(e, sg->x0 + sl * 0.42f, world_height_at(w, sg->x0 + sl * 0.42f) - 46.0f);
            if (s > 0 && (mu_pcg32_next_u32(&rng) % 2u)) {
                add_prickle(e, w, sg->x0 + sl * 0.68f, 0.0f, 28.0f);
                add_glim_arc(e, sg->x0 + sl * 0.68f, world_height_at(w, sg->x0 + sl * 0.68f) - 55.0f, 95.0f, PI_F * 1.15f, PI_F * 1.85f, 4);
            }
            if ((mu_pcg32_next_u32(&rng) % 3u) == 0u) {
                add_bloom(e, w, FORM_PUFF, sg->x0 + sl * 0.25f, 0.0f);
            }
        } else if (sg->kind == SEG_BOUNCE_CLIFF) {
            float bx = sg->x0 + sl * 0.41f;
            add_cap(e, ph, w, bx, 0.0f, 0.0f, 980.0f, false, 0.0f);
            add_glim_arc(e, bx + 50.0f, world_height_at(w, bx) - 180.0f, 110.0f, PI_F * 1.05f, PI_F * 1.80f, 5);
            add_seed(e, sg->x0 + sl * 0.66f, world_height_at(w, sg->x0 + sl * 0.66f) - 46.0f);
            if (stage >= 2u) add_prickle(e, w, sg->x0 + sl * 0.22f, 0.0f, 28.0f);
        } else if (sg->kind == SEG_CAVERN_SPLIT) {
            float mid_x = sg->x0 + sl * 0.50f;
            float mid_y = world_floor_y(w, mid_x, sg->y0 + 420.0f);
            add_sign(e, w, "split", sg->x0 + sl * 0.08f, 0.0f, 1.0f);
            add_decor(e, "ancient_arch", sg->x0 + sl * 0.22f, world_height_at(w, sg->x0 + sl * 0.22f) + 6.0f, 0, -1, 1.1f, 0.2f, false, false);
            add_seed(e, mid_x - 80.0f, mid_y - 46.0f);
            add_secret(e, mid_x + 90.0f, mid_y - 12.0f);
            add_bloom(e, w, (stage % 2u) ? FORM_EMBER : FORM_PUFF, mid_x - 180.0f, mid_y + 4.0f);
            if (stage >= 2u) {
                add_plug(e, ph, mid_x + 170.0f, mid_y - 30.0f, mid_y + 110.0f, 92.0f, MU_MIN(carry_swarm + 1, 4));
            }
            float wind_up[3][2] = {
                { sg->x0 + sl * 0.72f, mid_y - 40.0f },
                { sg->x0 + sl * 0.80f, (mid_y + sg->y1) * 0.5f },
                { sg->x0 + sl * 0.88f, sg->y1 - 50.0f }
            };
            add_wind(ph, wind_up, 3, 116.0f, 520.0f, true, false);
            add_glim_ground(e, w, sg->x0 + sl * 0.35f, sg->x0 + sl * 0.65f, 5, 44.0f);
            for (float gx = mid_x - 160.0f; gx <= mid_x + 160.0f; gx += 110.0f) {
                float fy = world_floor_y(w, gx, sg->y0 + 420.0f);
                add_decor(e, "glow_mushroom", gx, fy, 0, -1, 1.0f, gx * 0.01f, false, false);
                float cy = world_ceil_y(w, gx + 30.0f, sg->y0 + 420.0f);
                add_decor(e, "hanging_vine", gx + 30.0f, cy, 0, 1, 0.9f, gx * 0.02f, false, true);
            }
        } else if (sg->kind == SEG_LAGOON) {
            float surf_y = sg->param;
            uint32_t pool = add_water(ph, sg->x0 + sl * 0.14f, sg->x0 + sl * 0.86f, surf_y, surf_y + 520.0f);
            float mid_x = sg->x0 + sl * 0.48f;
            float bot_y = world_floor_y(w, mid_x, surf_y + 200.0f);
            add_seed(e, mid_x - 140.0f, bot_y - 46.0f);
            add_prickle(e, w, mid_x + 60.0f, bot_y - 28.0f, 30.0f);
            add_cap(e, ph, w, sg->x0 + sl * 0.72f, surf_y + 80.0f, 0.0f, 880.0f, true, 22.0f);
            add_shell(e, mid_x - 40.0f, bot_y + 4.0f, pool, surf_y - 120.0f);
            add_glim_arc(e, sg->x0 + sl * 0.72f, surf_y - 40.0f, 110.0f, PI_F * 1.1f, PI_F * 1.85f, 5);
            for (int f = 0; f < 5; f++) {
                if (e->fish_count < MAX_FISH) {
                    e->fish[e->fish_count].x = sg->x0 + sl * (0.28f + (float)f * 0.10f);
                    e->fish[e->fish_count].y = surf_y + 110.0f + (float)(f % 2) * 70.0f;
                    e->fish[e->fish_count].ax = 85.0f;
                    e->fish[e->fish_count].f = 0.34f;
                    e->fish[e->fish_count].ph = (float)f * 1.3f;
                    e->fish[e->fish_count].s = 0.9f;
                    e->fish_count++;
                }
            }
        } else if (sg->kind == SEG_WIND_SPIRE) {
            float bx = sg->x0 + sl * 0.50f;
            float by = world_height_at(w, bx);
            float ty = world_height_at(w, sg->x0 + sl * 0.72f);
            float spire_w[3][2] = { { bx, by - 30.0f }, { bx + sl * 0.10f, (by + ty) * 0.5f }, { sg->x0 + sl * 0.70f, ty - 60.0f } };
            add_wind(ph, spire_w, 3, 130.0f, 540.0f, true, false);
            add_cap(e, ph, w, bx - 60.0f, 0.0f, 0.12f, 940.0f, false, 0.0f);
            add_glim_arc(e, bx + sl * 0.08f, (by + ty) * 0.5f, 120.0f, PI_F * 1.0f, PI_F * 1.8f, 6);
            add_seed(e, sg->x0 + sl * 0.78f, ty - 48.0f);
        } else { /* SEG_ICE_SLIDE */
            if (ph->slick_count < MAX_SLICKS) {
                ph->slicks[ph->slick_count++] = (SlickZone){ sg->x0 + sl * 0.15f, sg->x0 + sl * 0.80f, 800.0f, 2900.0f };
            }
            add_bloom(e, w, FORM_EMBER, sg->x0 + sl * 0.16f, 0.0f);
            add_glim_ground(e, w, sg->x0 + sl * 0.25f, sg->x0 + sl * 0.70f, 7, 44.0f);
            add_frozen(e, ph, sg->x0 + sl * 0.52f, world_height_at(w, sg->x0 + sl * 0.52f) - 42.0f);
            if (stage >= 2u) {
                float tx = sg->x0 + sl * 0.34f;
                add_thin_ice(e, ph, tx - 90.0f, tx + 90.0f, world_height_at(w, tx), MU_MIN(carry_swarm + 2, 5));
                add_prickle(e, w, sg->x0 + sl * 0.74f, 0.0f, 28.0f);
            }
        }
    }

    // Final Sanctuary Glimmers + Great Sunbud
    add_glim_ground(e, w, cx + 80.0f, world_w - 540.0f, 6, 44.0f);
    e->goal_x = world_w - 420.0f;
    e->goal_y = world_height_at(w, e->goal_x) + 6.0f;
    e->has_goal = true;

    scatter_flora(e, w, &rng, id);
    world_stamp_wake(w, e->start_x, e->start_y, 140.0f, 95.0f);
    int start_cnt = MU_CLAMP(carry_swarm, 1, 12);
    physics_add(ph, start_cnt, e->start_x, e->start_y, 0.0f, 0.0f, 1.0f);
}

void level_build(LevelId id, World *w, Physics *ph, Entities *e) {
    level_build_stage(1u, 0xDA001000ULL + (uint64_t)id, id, w, ph, e, 1);
}
