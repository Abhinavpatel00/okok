#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef DAWN_MOBILE
#include "vk_mobile.h"
static inline Upload *dawn_upload_begin(Gpu *g) { return begin_upload(g); }
static inline void dawn_upload_end(Gpu *g, Upload *u) { (void)g; end_upload(u); }
static inline void dawn_upload_image(Upload *u, ImageSub sub, const void *data, uint64_t size) {
    upload_image(u, sub, data, size);
}
#else
#include "vk.h"
static inline Upload *dawn_upload_begin(Gpu *g) { return upload_begin(g); }
static inline void dawn_upload_end(Gpu *g, Upload *u) { upload_end(g, u); }
static inline void dawn_upload_image(Upload *u, ImageSub sub, const void *data, uint64_t size) {
    upload_image(u, sub, (DataSpan){ data, size });
}
#endif
#include "mu/mu_pcg.h"

#define TAU_F 6.28318530718f
#define PI_F  3.14159265359f

#define MAX_ATLAS_SPRITES 128
#define MAX_GLYPHS        128
#define MAX_BODIES        64
#define MAX_BODY_VERTS    32
#define MAX_SPRITES       4096
#define MAX_BLOB_VERTS    32768
#define MAX_WATERS        8
#define MAX_COLLIDERS     256
#define MAX_WINDS         16
#define MAX_SLICKS        16
#define MAX_SEEDS         64
#define MAX_GLIMS         512
#define MAX_CAPS          64
#define MAX_PRICKLES      64
#define MAX_SHELLS        16
#define MAX_SHEETS        16
#define MAX_ICICLES       32
#define MAX_FROZEN        16
#define MAX_BLOOMS        24
#define MAX_PLUGS         16
#define MAX_SIGNS         32
#define MAX_SECRETS       16
#define MAX_CHECKS        16
#define MAX_FISH          64
#define MAX_DECOR         2048
#define MAX_BG_ITEMS      512
#define MAX_PARTS         512
#define MAX_BIOMES        16
#define MAX_GROUND_PTS    128

/* ============================================================
 * GPU SHADER ABI (matches shaders/dawn.slang byte-for-byte)
 * ============================================================ */

typedef struct ALIGNAS(16) FrameData {
    float cam[4];         /* x, y, scale, tilt */
    float view[4];        /* res_x, res_y, base_scale, ref_y */
    float state[4];       /* time, dawn, aurora, zoom */
    float world_dim[4];   /* level_w, level_h, cell, frontier */
    float grid_dim[4];    /* nx, ny, px_world, px_sky */
    float tint_night[4];  /* rgb playTint, w paper_strength */
    float style[4];       /* lip, scallop, scallop_freq, bands */

    float sky_top[4];
    float sky_mid[4];
    float sky_hor[4];
    float sky_sun[4];

    float hills_base[4][4];
    float hills_f[4][4];
    float hills_col[4][4];

    float dusk[4][4];
    float water_col[3][4];
    float waters[8][4];

    uint32_t water_count;
    uint32_t sdf_id;
    uint32_t wake_id;
    uint32_t pal_id;
    uint32_t paper_id;
    uint32_t marks_id;
    uint32_t atlas_id;
    uint32_t linear_samp;
    uint32_t nearest_samp;
    uint32_t mirror_samp;
    uint32_t font_id;
    uint32_t pad1;
} FrameData;

typedef struct ALIGNAS(16) SpriteRec {
    float pos_size[4];
    float anchor_rot[4];
    float uv[4];
    float color[4];
    float fx[4];
} SpriteRec;

typedef struct ALIGNAS(16) BlobVert {
    float pos_uv[4];
    float g_mode[4];
    float col_top[4];
    float col_bot[4];
} BlobVert;

#ifndef DAWN_MOBILE
PUSH(DrawPush,
    uint64_t fd_addr;
    uint64_t sprites_addr;
    uint64_t blobs_addr;
    uint32_t u0;
    uint32_t u1;
    float    extra[4];
    uint32_t u2;
    uint32_t u3;
);
_Static_assert(offsetof(DrawPush, extra) == 32, "DrawPush ABI");
#endif

/* ============================================================
 * ASSETS
 * ============================================================ */

typedef struct AtlasSprite {
    char  name[32];
    float u0, v0, u1, v1;
    float w, h;
    float ax, ay;
} AtlasSprite;

typedef struct GlyphInfo {
    float u0, v0, u1, v1;
    float w, h;
    float bx, by;
    float adv;
    bool  valid;
} GlyphInfo;

typedef struct Assets {
    Image       atlas_img;
    Image       paper_img;
    Image       marks_img;
    Image       font_img;
    uint32_t    atlas_w, atlas_h;
    AtlasSprite sprites[MAX_ATLAS_SPRITES];
    uint32_t    sprite_count;
    GlyphInfo   glyphs[MAX_GLYPHS];
    float       font_size;
} Assets;

void assets_set_android_manager(void *mgr);
void assets_load(Gpu *g, Assets *a);
const AtlasSprite *assets_find(const Assets *a, const char *name);

/* ============================================================
 * WORLD & BIOMES
 * ============================================================ */

typedef enum LevelId {
    LEVEL_HUSH_HOLLOW = 0,
    LEVEL_SLUMBER_REEF,
    LEVEL_DROWSY_DRIFTS,
    LEVEL_COUNT
} LevelId;

typedef enum FormKind {
    FORM_NONE = 0,
    FORM_PUFF,
    FORM_STONE,
    FORM_EMBER
} FormKind;

typedef struct BiomeStop {
    float x;
    float roles[12][3]; /* linear RGB for the 12 terrain/cavern palette roles */
} BiomeStop;

typedef struct SkyStop {
    float top[3], mid[3], hor[3], sun[3];
    float hills[4][3];
} SkyStop;

typedef struct LevelTheme {
    const char *name;
    const char *subtitle;
    LevelId     id;
    float       w, h, cell;
    BiomeStop   biomes[MAX_BIOMES];
    uint32_t    biome_count;
    float       dusk[4][3];
    SkyStop     sky_night, sky_rise, sky_day;
    float       hills_base[4], hills_amp[4], hills_par[4];
    float       hills_f[4][4];
    float       style[4];
    float       water_col[3][3];
    float       night_tint[3];
    bool        aurora;
    bool        snow;
} LevelTheme;

typedef struct World {
    float    W, H, cell, inv_cell;
    uint32_t nx, ny, n;
    float   *wall;
    float   *back;
    float   *heights;
    uint16_t *sdf_rg16f; /* 2 * n half-floats for GPU texture */
    uint8_t *pal_rgba;  /* 256 x 12 x 4 RGBA8 */

    uint32_t wake_w, wake_h, wake_cell;
    uint8_t *wake;
    bool     wake_dirty;

    Image    sdf_tex;
    Image    pal_tex;
    Image    wake_tex;
    LevelTheme theme;
} World;

void  world_init(World *w, const LevelTheme *th);
void  world_free(Gpu *g, World *w);
void  world_ground(World *w, const float (*pts)[2], uint32_t count, float smooth_r);
void  world_add_tube(World *w, const float (*pts)[3], uint32_t count, float k);
void  world_carve_tube(World *w, const float (*pts)[3], uint32_t count, float k, bool open);
void  world_finalize(Gpu *g, World *w);
void  world_upload_wake(Gpu *g, World *w);
bool  world_stamp_wake(World *w, float x, float y, float r, float soft);
float world_wake_at(const World *w, float x, float y);
float world_sdf(const World *w, float x, float y);
void  world_grad(const World *w, float x, float y, float *nx, float *ny);
float world_height_at(const World *w, float x);
float world_floor_y(const World *w, float x, float y);
float world_ceil_y(const World *w, float x, float y);
bool  world_in_cave(const World *w, float x, float y);

/* ============================================================
 * PHYSICS (240 Hz soft-body rings)
 * ============================================================ */

typedef struct Body {
    uint32_t id;
    int      count;
    float    R;
    int      n;
    float    px[MAX_BODY_VERTS], py[MAX_BODY_VERTS];
    float    ox[MAX_BODY_VERTS], oy[MAX_BODY_VERTS];
    float    vx[MAX_BODY_VERTS], vy[MAX_BODY_VERTS];
    float    rx[MAX_BODY_VERTS], ry[MAX_BODY_VERTS];
    float    rm[MAX_BODY_VERTS];
    float    L0, A0;
    float    s;
    float    cx, cy, pcx, pcy;
    float    vx_avg, vy_avg;
    float    angle, ang_vel;
    float    air, ground_t;
    float    cnx, cny;
    int      contacts;
    float    impact;
    float    squash, sq, sq_v, gnd;
    float    no_merge;
    bool     bubble;
    float    in_wind;
    float    ax, ay;
    float    bounce_cd;
    float    wet, swim_cd, hurt_cd;
    float    age;
    bool     dead;
} Body;

typedef struct Collider {
    float x, y, r;
    float dx, dy;
    float bounce;
    float nx, ny;
    bool  slick;
    bool  active;
    bool  hit;
} Collider;

typedef struct WindStream {
    float pts[48][2];
    uint32_t pt_count;
    float r, speed;
    bool  carry_all;
    bool  bubbles;
} WindStream;

typedef struct WaterPool {
    float x0, x1, y, y1, target;
} WaterPool;

typedef struct SlickZone {
    float x0, x1, y0, y1;
} SlickZone;

typedef struct Physics {
    World     *world;
    Body       bodies[MAX_BODIES];
    uint32_t   body_count;
    uint32_t   next_id;
    Collider   colliders[MAX_COLLIDERS];
    uint32_t   collider_count;
    WindStream winds[MAX_WINDS];
    uint32_t   wind_count;
    WaterPool  waters[MAX_WATERS];
    uint32_t   water_count;
    SlickZone  slicks[MAX_SLICKS];
    uint32_t   slick_count;

    FormKind   form;
    float      morph;
    float      tilt, tilt_v;
    bool       gather;
    float      charge;
    bool       charging;
    float      jump_buffer, jump_power;
    float      time;

    /* Event flags read by game loop */
    bool       ev_landed;
    float      ev_land_speed;
    bool       ev_jumped;
    bool       ev_split;
    bool       ev_merged;
    bool       ev_hurt;
    float      ev_hurt_x, ev_hurt_y;
} Physics;

void  physics_init(Physics *ph, World *w);
Body *physics_add(Physics *ph, int count, float x, float y, float vx, float vy, float scale);
void  physics_step(Physics *ph, float dt);
bool  physics_jump(Physics *ph, float power, float mult);
void  physics_split_all(Physics *ph);
Body *physics_leader(Physics *ph);
int   physics_total(const Physics *ph);

/* ============================================================
 * BLOB VISUALIZER (fluid spline + ink contour + lantern stalk)
 * ============================================================ */

typedef struct BlobVisState {
    uint32_t body_id;
    float    ea, eb, eva, evb;
    float    sh, shv, sink, sinkv;
    float    adx, ady, turn;
    float    w3r, w3i, w3vr, w3vi;
    float    w4r, w4i, w4vr, w4vi;
    float    soft, gnd, sx, sy, load;
    float    tx, ty, tvx, tvy;
    float    ax, ay, L;
    float    roll, rollv, rollw;
    float    fx, fy, fz;
    float    look, looky, blink;
    float    scared, joy, idle, dizzy;
    uint32_t seen_frame;
} BlobVisState;

typedef struct Blobs {
    BlobVisState states[MAX_BODIES];
    uint32_t     count;
    uint32_t     frame;
} Blobs;

void blobs_init(Blobs *b);
void blobs_update_and_build(Blobs *b, const Physics *ph, const World *w, const Assets *as,
                            float alpha, float dt, float time, float form_k, bool asleep,
                            BlobVert *out_verts, uint32_t *out_vert_count, uint32_t max_verts,
                            SpriteRec *out_faces, uint32_t *out_face_count, uint32_t max_faces);

/* ============================================================
 * ENTITIES, DECOR & PARTICLES
 * ============================================================ */

typedef struct ParticlePool {
    float    x[MAX_PARTS], y[MAX_PARTS], vx[MAX_PARTS], vy[MAX_PARTS];
    float    sz[MAX_PARTS], life[MAX_PARTS], ttl[MAX_PARTS];
    float    r[MAX_PARTS], g[MAX_PARTS], b[MAX_PARTS], a[MAX_PARTS];
    uint8_t  kind[MAX_PARTS]; /* 0=glow, 1=petal, 2=snow */
    float    ang[MAX_PARTS], spin[MAX_PARTS];
    uint32_t count;
    mu_pcg32 rng;
} ParticlePool;

typedef struct Entities {
    struct { float x, y, ph; bool taken; } seeds[MAX_SEEDS];
    uint32_t seed_count;

    struct { float x, y, ph; bool taken; uint32_t pull_id; float pt; } glims[MAX_GLIMS];
    uint32_t glim_count;

    struct { float x, y, a, sq, sq_v; uint32_t col_idx; bool jelly; float y0, ph, bob; } caps[MAX_CAPS];
    uint32_t cap_count;

    struct { float x, y, r, ph, hit; } prickles[MAX_PRICKLES];
    uint32_t prickle_count;

    struct { float x, y, to; uint32_t pool_idx; bool open; float t; } shells[MAX_SHELLS];
    uint32_t shell_count;

    struct { float x0, x1, y; int need; uint32_t col_start, col_count; float crack; bool broken; } sheets[MAX_SHEETS];
    uint32_t sheet_count;

    struct { float x, y, len, ph, t, fx, fy, vx, vy; uint8_t state; } icicles[MAX_ICICLES];
    uint32_t icicle_count;

    struct { float x, y, hp, hp0, hit, cd; uint32_t col_idx; bool broken; } frozens[MAX_FROZEN];
    uint32_t frozen_count;

    struct { float x, y, cd, ph; FormKind type; } blooms[MAX_BLOOMS];
    uint32_t bloom_count;

    struct { float x, y_up, y_down, y, r; int need; float load, eye; bool latched; uint32_t col_idx; } plugs[MAX_PLUGS];
    uint32_t plug_count;

    struct { float x, y, s, seed; char kind[16]; } signs[MAX_SIGNS];
    uint32_t sign_count;

    struct { float x, y, t; bool found; } secrets[MAX_SECRETS];
    uint32_t secret_count;

    struct { float x, y; bool lit; float t; } checks[MAX_CHECKS];
    uint32_t check_count;

    struct { float x, y, ax, f, ph, s; } fish[MAX_FISH];
    uint32_t fish_count;

    struct { float x, y, nx, ny, s, seed, bend, bend_v, wt; char spr[32]; bool awake, front, hang; } decor[MAX_DECOR];
    uint32_t decor_count;

    struct { float x, y, s, depth; char spr[32]; bool fg; } bg_items[MAX_BG_ITEMS];
    uint32_t bg_count;

    float    goal_x, goal_y;
    bool     has_goal, goal_open;
    float    goal_t;

    float    start_x, start_y;
    int      got_seeds, got_glims, got_secrets;
    int      total_seeds, total_glims, total_secrets;
    int      decor_woken;
    float    wind_acc;

    int      score, combo;
    float    combo_t;
    int      shield, shield_prog;
    bool     ev_seed, ev_glim, ev_secret, ev_hurt, game_over;
} Entities;

void level_build(LevelId id, World *w, Physics *ph, Entities *e);
void level_build_stage(uint32_t stage, uint64_t seed, LevelId start_biome,
                       World *w, Physics *ph, Entities *e, int carry_swarm);
void entities_step(Entities *e, World *w, Physics *ph, ParticlePool *pp,
                   float dt, float time, FormKind *cur_form, float *form_t,
                   bool *out_finished, float *out_shake, float *out_dawn_boost);
void entities_draw_world(const Entities *e, const Physics *ph, const Assets *as,
                         float time, float cam_x, float cam_y, float view_w, float view_h,
                         int layer, /* 0=backdrop, 1=play, 2=foreground */
                         SpriteRec *out, uint32_t *cnt, uint32_t max_cnt);
void particles_spawn(ParticlePool *pp, float x, float y, float vx, float vy,
                     float sz, float ttl, float r, float g, float b, float a, uint8_t kind);
void particles_step_and_draw(ParticlePool *pp, const Assets *as, float dt, float gx, float gy,
                             SpriteRec *out, uint32_t *cnt, uint32_t max_cnt);
