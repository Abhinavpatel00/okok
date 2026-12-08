/*
 * dawnlings.c — Single-file Dawnlings engine (Desktop Vulkan + Android vk_mobile)
 *
 * Table of Contents:
 *   1. Platform & Library Includes
 *   2. Constants, GPU Shader ABI & Core Types
 *   3. Assets & KTX2 / ASTC Texture Loader
 *   4. Streaming SDF World & Dawn Wake
 *   5. Soft-Body Physics & Movement Model
 *   6. Soft-Body Blob Visualizer, Stalk & Expressions
 *   7. Entities, Interactive Mechanics, Particles & CamSpring
 *   8. Biomes, Procedural Journey Director & C1 Terrain Generator
 *   9. Shared Sky & Math Helpers
 *  10. Desktop Entry & Renderer (#ifndef DAWN_MOBILE)
 *  11. Android Entry & Renderer (#ifdef DAWN_MOBILE)
 */

/* ============================================================
 * 1. PLATFORM & LIBRARY INCLUDES
 * ============================================================ */
#ifdef DAWN_MOBILE
#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <time.h>
#include <vulkan/vulkan.h>
#else
#include <limits.h>
#endif

#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TAG        "dawnlings"
#define MU_LOG_TAG TAG
#include "mu/mu_log.h"

/* ============================================================
 * 2. CONSTANTS, GPU SHADER ABI & CORE TYPES
 * ============================================================ */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef DAWN_MOBILE
#include "fg_mobile.h"
#include "vk_mobile.h"
#else
#include "../../mugfx/desktop/fg.h"
#include "../../mugfx/desktop/vk.h"
#endif
#include "mu/mu_color.h"
#include "mu/mu_math.h"
#include "mu/mu_pcg.h"
#include "mu/mu_stats.h"

#define TAU_F 6.28318530718f
#define PI_F  3.14159265359f

#define MAX_ATLAS_SPRITES 256
#define MAX_GLYPHS        128
#define MAX_BODIES        64
#define MAX_BODY_VERTS    32
#define MAX_SPRITES       4096
#define MAX_BLOB_VERTS    32768
#define MAX_WATERS        16
#define MAX_COLLIDERS     384
#define MAX_WINDS         24
#define MAX_SLICKS        24
#define MAX_SEEDS         96
#define MAX_GLIMS         768
#define MAX_CAPS          96
#define MAX_PRICKLES      96
#define MAX_SHELLS        24
#define MAX_SHEETS        24
#define MAX_ICICLES       48
#define MAX_FROZEN        24
#define MAX_BLOOMS        32
#define MAX_PLUGS         24
#define MAX_SIGNS         32
#define MAX_SECRETS       24
#define MAX_CHECKS        24
#define MAX_FISH          128
#define MAX_DECOR         2560
#define MAX_BG_ITEMS      640
#define MAX_PARTS         1024
#define MAX_BIOMES        16
#define MAX_GROUND_PTS    256
#define MAX_LILIES        32
#define MAX_PLATS         24
#define MAX_SWITCHES      24

#define WORLD_CELL        4.0f
#define WORLD_H           2688.0f
#define WORLD_CHUNK_W     1024.0f
#define WORLD_CHUNKS      4u
#define WORLD_WIN_W       (WORLD_CHUNK_W * (float)WORLD_CHUNKS)
#define WORLD_CHUNK_PAD   8u
#define WORLD_CHUNK_CELLS 256u
#define WORLD_TEX_NX      (WORLD_CHUNK_CELLS + 2u * WORLD_CHUNK_PAD)                     /* 272 */
#define WORLD_NY          ((uint32_t)(WORLD_H / WORLD_CELL) + 1u)                        /* 673 */
#define WORLD_CPU_NX      (WORLD_CHUNKS * WORLD_CHUNK_CELLS + 2u * WORLD_CHUNK_PAD + 1u) /* 1041 */
#define WORLD_REBASE_X    32768.0f

/* ============================================================
 * GPU SHADER ABI (matches shaders/dawn.slang byte-for-byte)
 * ============================================================ */

typedef struct ALIGNAS(16) FrameData {
    float cam[4];        /* x, y, scale, tilt */
    float view[4];       /* res_x, res_y, base_scale, ref_y */
    float state[4];      /* time, dawn, aurora, zoom */
    float world_dim[4];  /* level_w, level_h, cell, frontier */
    float grid_dim[4];   /* nx, ny, px_world, px_sky */
    float tint_night[4]; /* rgb playTint, w paper_strength */
    float style[4];      /* lip, scallop, scallop_freq, bands */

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
    uint32_t sdf_id0;
    uint32_t sdf_id1;
    uint32_t sdf_id2;
    uint32_t sdf_id3;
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
    uint32_t pad2;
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
PUSH(DrawPush, uint64_t fd_addr; uint64_t sprites_addr; uint64_t blobs_addr; uint32_t u0; uint32_t u1; float extra[4];
     uint32_t u2; uint32_t u3;);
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
    uint32_t    atlas_mips, paper_mips, marks_mips, font_mips;
    AtlasSprite sprites[MAX_ATLAS_SPRITES];
    uint32_t    sprite_count;
    GlyphInfo   glyphs[MAX_GLYPHS];
    float       font_size;
} Assets;

void               assets_load(Gpu *g, Assets *a);
const AtlasSprite *assets_find(const Assets *a, const char *name);

/* ============================================================
 * WORLD & BIOMES
 * ============================================================ */

typedef enum BiomeId {
    BIOME_GLADE = 0,
    BIOME_GROTTO,
    BIOME_REEF,
    BIOME_CANOPY,
    BIOME_BIOLUME,
    BIOME_SPIRE,
    BIOME_CRYSTAL,
    BIOME_SANCTUARY,
    BIOME_COUNT
} BiomeId;

typedef enum FormKind { FORM_NONE = 0, FORM_PUFF, FORM_STONE, FORM_EMBER } FormKind;

typedef struct BiomeStop {
    float x;
    float roles[12][3]; /* linear RGB for the 12 terrain/cavern palette roles */
} BiomeStop;

typedef struct SkyStop {
    float top[3], mid[3], hor[3], sun[3];
    float hills[4][3];
} SkyStop;

typedef struct BiomeProfile {
    const char *name;
    const char *subtitle;
    BiomeId     id;
    float       dusk[4][3];
    SkyStop     sky_night, sky_rise, sky_day;
    float       hills_base[4], hills_amp[4], hills_par[4];
    float       hills_f[4][4];
    float       style[4];
    float       water_col[3][3];
    float       night_tint[3];
    float       aurora;
    float       snow;
    float       roles[12][3];
} BiomeProfile;

typedef struct LevelTheme {
    const char *name;
    const char *subtitle;
    BiomeId     id;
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
    float       aurora;
    float       snow;
} LevelTheme;

typedef struct World {
    float     win_x0, W, H, cell, inv_cell;
    double    total_origin_x;
    uint32_t  cpu_nx, ny, n;
    uint64_t  chunk_idx;
    float    *wall;
    float    *back;
    float    *heights;
    uint16_t *chunk_rg16f; /* WORLD_TEX_NX * ny * 2 half-floats */
    uint8_t  *pal_rgba;    /* 256 x 12 x 4 RGBA8 */

    uint32_t wake_w, wake_h, wake_cell;
    uint8_t *wake;
    bool     wake_dirty;
    float    wake_timer;

    Image      sdf_chunks[WORLD_CHUNKS];
    Image      pal_tex;
    Image      wake_tex;
    LevelTheme theme;
    BiomeId    chunk_biomes[WORLD_CHUNKS + 2u];
    uint64_t   run_seed;
} World;

void  world_init_stream(World *w, uint64_t seed);
void  world_free(Gpu *g, World *w);
void  world_upload_chunk(Gpu *g, World *w, uint32_t local_chunk);
void  world_upload_pal(Gpu *g, World *w);
void  world_upload_wake(Gpu *g, World *w, float dt, bool force);
void  world_shift_window(World *w);
bool  world_stamp_wake(World *w, float x, float y, float r, float soft);
float world_wake_at(const World *w, float x, float y);
float world_sdf(const World *w, float x, float y);
void  world_grad(const World *w, float x, float y, float *nx, float *ny);
float world_height_at(const World *w, float x);
float world_floor_y(const World *w, float x, float y);
float world_ceil_y(const World *w, float x, float y);
bool  world_in_cave(const World *w, float x, float y);
void  world_sculpt_ground_range(World *w, uint32_t i0, uint32_t i1, const float (*pts)[2], uint32_t count,
                                float smooth_r);
void  world_carve_tube_range(World *w, const float (*pts)[3], uint32_t count, float k, bool open);
void  world_add_tube_range(World *w, const float (*pts)[3], uint32_t count, float k);

/* ============================================================
 * PHYSICS (240 Hz soft-body rings)
 * ============================================================ */

typedef enum MoveState {
    MOVE_GROUNDED = 0,
    MOVE_ROLLING,
    MOVE_AIRBORNE,
    MOVE_BOUNCING,
    MOVE_GLIDING,
    MOVE_DIVING,
    MOVE_UNDERWATER,
} MoveState;

typedef struct Body {
    uint32_t  id;
    int       count;
    float     R;
    int       n;
    float     px[MAX_BODY_VERTS], py[MAX_BODY_VERTS];
    float     ox[MAX_BODY_VERTS], oy[MAX_BODY_VERTS];
    float     vx[MAX_BODY_VERTS], vy[MAX_BODY_VERTS];
    float     rx[MAX_BODY_VERTS], ry[MAX_BODY_VERTS];
    float     rm[MAX_BODY_VERTS];
    float     L0, A0;
    float     s;
    float     cx, cy, pcx, pcy;
    float     vx_avg, vy_avg;
    float     angle, ang_vel;
    float     air, ground_t, coyote_t;
    float     cnx, cny;
    int       contacts;
    float     impact;
    float     squash, sq, sq_v, gnd;
    float     no_merge;
    bool      bubble;
    float     in_wind;
    float     ax, ay;
    float     bounce_cd;
    float     wet, swim_cd, hurt_cd, dive_cd;
    float     age;
    int       air_jumps;
    float     jump_hold_t, flutter_cd;
    MoveState move_state;
    bool      dead;
} Body;

typedef struct Collider {
    float x, y, r;
    float dx, dy;
    float bounce;
    float nx, ny;
    float carry_vx, carry_vy;
    bool  slick;
    bool  active;
    bool  hit;
} Collider;

typedef struct WindStream {
    float    pts[48][2];
    uint32_t pt_count;
    float    r, speed;
    bool     carry_all;
    bool     bubbles;
} WindStream;

typedef struct WaterPool {
    float x0, x1, y, y1, target;
    float flow_vx;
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

    FormKind form;
    float    morph;
    float    tilt, tilt_v;
    bool     gather;
    float    charge;
    bool     charging;
    float    jump_buffer, jump_power;
    bool     hop_held;
    bool     dive_req;
    float    time;

    /* Event flags read by game loop */
    bool  ev_landed;
    float ev_land_speed;
    bool  ev_jumped;
    bool  ev_fluttered;
    bool  ev_split;
    bool  ev_merged;
    bool  ev_hurt;
    float ev_hurt_x, ev_hurt_y;
} Physics;

void  physics_init(Physics *ph, World *w);
Body *physics_add(Physics *ph, int count, float x, float y, float vx, float vy, float scale);
void  physics_step(Physics *ph, float dt);
bool  physics_jump(Physics *ph, float power, float mult);
bool  physics_press_hop(Physics *ph);
void  physics_hold_hop(Physics *ph, float dt, bool held);
void  physics_dive(Physics *ph);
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
void blobs_update_and_build(Blobs *b, const Physics *ph, const World *w, const Assets *as, float alpha, float dt,
                            float time, float form_k, bool asleep, BlobVert *out_verts, uint32_t *out_vert_count,
                            uint32_t max_verts, SpriteRec *out_faces, uint32_t *out_face_count, uint32_t max_faces);

/* ============================================================
 * ENTITIES, DECOR & PARTICLES
 * ============================================================ */

typedef struct ParticlePool {
    float    x[MAX_PARTS], y[MAX_PARTS], vx[MAX_PARTS], vy[MAX_PARTS];
    float    sz[MAX_PARTS], life[MAX_PARTS], ttl[MAX_PARTS];
    float    r[MAX_PARTS], g[MAX_PARTS], b[MAX_PARTS], a[MAX_PARTS];
    uint8_t  kind[MAX_PARTS]; /* 0=glow, 1=petal, 2=snow, 3=ring_halo, 4=star */
    float    ang[MAX_PARTS], spin[MAX_PARTS];
    uint32_t count;
    mu_pcg32 rng;
} ParticlePool;

typedef struct Entities {
    struct {
        float x, y, ph;
        bool  taken;
    } seeds[MAX_SEEDS];
    uint32_t seed_count;

    struct {
        float    x, y, ph;
        bool     taken;
        uint32_t pull_id;
        float    pt;
        uint8_t  kind;
    } glims[MAX_GLIMS];
    uint32_t glim_count;

    struct {
        float    x, y, a, sq, sq_v;
        uint32_t col_idx;
        bool     jelly;
        bool     gold;
        float    y0, ph, bob;
    } caps[MAX_CAPS];
    uint32_t cap_count;

    struct {
        float x, y, r, ph, hit;
        bool  thorn;
    } prickles[MAX_PRICKLES];
    uint32_t prickle_count;

    struct {
        float    x, y, to;
        uint32_t pool_idx;
        bool     open;
        float    t;
    } shells[MAX_SHELLS];
    uint32_t shell_count;

    struct {
        float    x0, x1, y;
        int      need;
        uint32_t col_start, col_count;
        float    crack;
        bool     broken;
    } sheets[MAX_SHEETS];
    uint32_t sheet_count;

    struct {
        float   x, y, len, ph, t, fx, fy, vx, vy;
        uint8_t state;
    } icicles[MAX_ICICLES];
    uint32_t icicle_count;

    struct {
        float    x, y, hp, hp0, hit, cd;
        uint32_t col_idx;
        bool     broken;
    } frozens[MAX_FROZEN];
    uint32_t frozen_count;

    struct {
        float    x, y, cd, ph;
        FormKind type;
    } blooms[MAX_BLOOMS];
    uint32_t bloom_count;

    struct {
        float    x, y_up, y_down, y, r;
        int      need;
        float    load, eye;
        bool     latched;
        uint32_t col_idx;
    } plugs[MAX_PLUGS];
    uint32_t plug_count;

    struct {
        float x, y, s, seed;
        char  kind[16];
    } signs[MAX_SIGNS];
    uint32_t sign_count;

    struct {
        float   x, y, t;
        bool    found;
        uint8_t kind;
    } secrets[MAX_SECRETS]; /* 0=moonblossom, 1=shield_dew, 2=star_relic */
    uint32_t secret_count;

    struct {
        float    x, y;
        bool     lit;
        float    t;
        BiomeId  biome;
        uint32_t dist_m;
    } checks[MAX_CHECKS]; /* Endless Shrines! */
    uint32_t check_count;

    struct {
        float   x, y, ax, f, ph, s;
        uint8_t kind;
    } fish[MAX_FISH];
    uint32_t fish_count;

    struct {
        float x, y, nx, ny, s, seed, bend, bend_v, wt;
        char  spr[32];
        bool  awake, front, hang;
    } decor[MAX_DECOR];
    uint32_t decor_count;

    struct {
        float x, y, s, depth;
        char  spr[32];
        bool  fg;
    } bg_items[MAX_BG_ITEMS];
    uint32_t bg_count;

    struct {
        float    x, y0, y, vy, r, tilt, ph;
        uint32_t col_idx, pool_idx;
        bool     active;
    } lilies[MAX_LILIES];
    uint32_t lily_count;

    struct {
        float    x0, y0, dx, dy, x, y, vx, vy, r, freq, ph;
        uint32_t col_idx;
        uint8_t  kind;
        bool     active;
    } plats[MAX_PLATS];
    uint32_t plat_count;

    /* Crystal chime switch: kind 0=toggle wind, 1=drain pool, 2=start plat, 3=open shrine gate */
    struct {
        float    x, y, ph, hit_t;
        uint8_t  kind;
        uint32_t target_idx;
        bool     triggered;
    } switches[MAX_SWITCHES];
    uint32_t switch_count;

    float start_x, start_y;
    int   got_seeds, got_glims, got_secrets, shrines_lit;
    int   total_seeds, total_glims, total_secrets;
    int   decor_woken;
    float wind_acc;

    int   score, combo;
    float combo_t;
    int   shield, shield_prog;
    bool  ev_seed, ev_glim, ev_secret, ev_hurt, ev_shrine, ev_shield, ev_switch, game_over;
    char  toast[64];
    float toast_t;
} Entities;

typedef struct CamSpring {
    float x, y;
    float vx, vy;
    float zoom, zv;
    float look_x, look_y;
    float land_ant_y;
    float tilt, tv;
    bool  initialized;
} CamSpring;

void cam_spring_init(CamSpring *c, float x, float y, float zoom);
void cam_spring_rebase(CamSpring *c, float dx);
void cam_spring_step(CamSpring *c, const Physics *ph, const World *w, float dt, float alpha);

typedef struct WorldGenState {
    uint64_t seed;
    uint64_t chunk_idx;
    float    cur_y;
    float    end_slope;
    BiomeId  cur_biome;
    uint32_t biome_rem;
    uint32_t last_arch;
    uint32_t chunks_since_shrine;

    /* Hierarchical Journey Director state */
    BiomeId  recent_biomes[3];
    uint32_t recent_enc[4];
    float    tension;      /* 0..1 wave modulated difficulty & pacing */
    float    player_skill; /* 0..1 adaptive estimator from clean combos & hurts */
    int      hurts_window;
    int      seeds_window;
    uint32_t multi_rem;  /* remaining chunks of a multi-chunk encounter */
    uint32_t active_enc; /* current encounter archetype ID */
    uint32_t shrine_count;
} WorldGenState;

void journey_start(uint64_t seed, World *w, Physics *ph, Entities *e, WorldGenState *gs);
void journey_stream_update(Gpu *g, World *w, Physics *ph, Entities *e, ParticlePool *pp, Blobs *bl, CamSpring *cam,
                           WorldGenState *gs, float *cam_x, float *cam_y);
void journey_eval_theme_at(const World *w, const WorldGenState *gs, float world_x, LevelTheme *out);
void biome_profile(BiomeId id, BiomeProfile *out);
void entities_step_fixed(Entities *e, Physics *ph, float dt, float time);
void entities_step(Entities *e, World *w, Physics *ph, ParticlePool *pp, float dt, float time, FormKind *cur_form,
                   float *form_t, float *out_shake, float *out_dawn_boost);
void entities_draw_world(const Entities *e, const Physics *ph, const Assets *as, float time, float cam_x, float cam_y,
                         float view_w, float view_h, int layer, /* 0=backdrop, 1=play, 2=foreground */
                         SpriteRec *out, uint32_t *cnt, uint32_t max_cnt);
void particles_spawn(ParticlePool *pp, float x, float y, float vx, float vy, float sz, float ttl, float r, float g,
                     float b, float a, uint8_t kind);
void particles_step_and_draw(ParticlePool *pp, const Assets *as, float dt, float gx, float gy, SpriteRec *out,
                             uint32_t *cnt, uint32_t max_cnt);

#include "mu/mu_macros.h"
#include "mu/mu_noise_math.h"
#ifdef DAWN_MOBILE
#include "spirv.h"
#else
#include "mu/mu_easing.h"
#include "mu/mu_input.h"
#include "mu/mu_time.h"
#include "platform.h"
#endif

/* ============================================================
 * 3. ASSETS
 * ============================================================ */

#ifndef DAWN_MOBILE
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif

void assets_load(Gpu *g, Assets *a) {
    memset(a, 0, sizeof *a);
    a->atlas_img = upload_texture(g, "art/atlas.ktx2", "art/atlas.png", &a->atlas_w, &a->atlas_h, &a->atlas_mips);
    a->paper_img = upload_texture(g, "art/paper.ktx2", "art/paper.png", NULL, NULL, &a->paper_mips);
    a->marks_img = upload_texture(g, "art/marks.ktx2", "art/marks.png", NULL, NULL, &a->marks_mips);
    a->font_img  = upload_texture(g, "art/font.ktx2", "art/font.png", NULL, NULL, &a->font_mips);

    size_t   asz  = 0;
    uint8_t *abuf = load_file_bytes("art/atlas.txt", &asz);
    if (!abuf) {
        fprintf(stderr, "dawnlings: missing art/atlas.txt\n");
        exit(1);
    }
    char    *p  = (char *)abuf;
    uint32_t aw = 0, ah = 0, cnt = 0;
    int      off = 0;
    if (sscanf(p, "%u %u %u%n", &aw, &ah, &cnt, &off) != 3) {
        fprintf(stderr, "dawnlings: malformed art/atlas.txt\n");
        exit(1);
    }
    p += off;
    for (uint32_t i = 0; i < cnt && i < MAX_ATLAS_SPRITES; i++) {
        AtlasSprite *s    = &a->sprites[a->sprite_count];
        int          step = 0;
        if (sscanf(p, "%31s %f %f %f %f %f %f %f %f%n", s->name, &s->u0, &s->v0, &s->u1, &s->v1, &s->w, &s->h, &s->ax,
                   &s->ay, &step) == 9) {
            a->sprite_count++;
            p += step;
        }
    }
    free(abuf);

    size_t   fsz  = 0;
    uint8_t *fbuf = load_file_bytes("art/font.txt", &fsz);
    if (!fbuf) {
        fprintf(stderr, "dawnlings: missing art/font.txt\n");
        exit(1);
    }
    p           = (char *)fbuf;
    uint32_t fw = 0, fh = 0, gcnt = 0;
    off = 0;
    if (sscanf(p, "%u %u %f %u%n", &fw, &fh, &a->font_size, &gcnt, &off) != 4) {
        fprintf(stderr, "dawnlings: malformed art/font.txt\n");
        exit(1);
    }
    p += off;
    for (uint32_t i = 0; i < gcnt; i++) {
        uint32_t  code = 0;
        GlyphInfo gi   = {0};
        int       step = 0;
        if (sscanf(p, "%u %f %f %f %f %f %f %f %f %f%n", &code, &gi.u0, &gi.v0, &gi.u1, &gi.v1, &gi.w, &gi.h, &gi.bx,
                   &gi.by, &gi.adv, &step) == 10 &&
            code < MAX_GLYPHS) {
            gi.valid        = true;
            a->glyphs[code] = gi;
            p += step;
        }
    }
    free(fbuf);
}

const AtlasSprite *assets_find(const Assets *a, const char *name) {
    for (uint32_t i = 0; i < a->sprite_count; i++) {
        if (strcmp(a->sprites[i].name, name) == 0)
            return &a->sprites[i];
    }
    return &a->sprites[0];
}

/* ============================================================
 * 4. STREAMING SDF WORLD & DAWN WAKE
 * ============================================================ */

static float cpu_x0(const World *w) { return w->win_x0 - (float)WORLD_CHUNK_PAD * w->cell; }

void world_init_stream(World *w, uint64_t seed) {
    memset(w, 0, sizeof *w);
    w->run_seed = seed;
    w->win_x0   = 0.0f;
    w->W        = WORLD_WIN_W;
    w->H        = WORLD_H;
    w->cell     = WORLD_CELL;
    w->inv_cell = 1.0f / WORLD_CELL;
    w->cpu_nx   = WORLD_CPU_NX;
    w->ny       = WORLD_NY;
    w->n        = w->cpu_nx * w->ny;

    w->wall        = malloc(w->n * sizeof(float));
    w->back        = malloc(w->n * sizeof(float));
    w->heights     = malloc(w->cpu_nx * sizeof(float));
    w->chunk_rg16f = malloc((size_t)WORLD_TEX_NX * w->ny * 2u * sizeof(uint16_t));
    w->pal_rgba    = malloc(256u * 12u * 4u);

    w->wake_cell = 16u;
    w->wake_w    = (uint32_t)(WORLD_WIN_W / (float)w->wake_cell);
    w->wake_h    = (uint32_t)ceilf(WORLD_H / (float)w->wake_cell);
    w->wake      = calloc((size_t)w->wake_w * w->wake_h, 1u);

    for (uint32_t i = 0; i < w->n; i++) {
        w->wall[i] = 1e6f;
        w->back[i] = 1e6f;
    }
    for (uint32_t i = 0; i < w->cpu_nx; i++) {
        w->heights[i] = 1480.0f;
    }
}

void world_free(Gpu *g, World *w) {
    if (g) {
        for (uint32_t i = 0; i < WORLD_CHUNKS; i++) {
            if (HANDLE_VALID(w->sdf_chunks[i]))
                image_destroy(g, w->sdf_chunks[i]);
        }
        if (HANDLE_VALID(w->pal_tex))
            image_destroy(g, w->pal_tex);
        if (HANDLE_VALID(w->wake_tex))
            image_destroy(g, w->wake_tex);
    }
    free(w->wall);
    free(w->back);
    free(w->heights);
    free(w->chunk_rg16f);
    free(w->pal_rgba);
    free(w->wake);
    memset(w, 0, sizeof *w);
}

void world_sculpt_ground_range(World *w, uint32_t i0, uint32_t i1, const float (*pts)[2], uint32_t count,
                               float smooth_r) {
    if (count < 2u || i0 >= w->cpu_nx)
        return;
    if (i1 >= w->cpu_nx)
        i1 = w->cpu_nx - 1u;
    float    x_base = cpu_x0(w);
    uint32_t span   = i1 - i0 + 1u;

    uint32_t k = 0;
    for (uint32_t i = i0; i <= i1; i++) {
        float x = x_base + (float)i * w->cell;
        while (k + 2u < count && x > pts[k + 1][0])
            k++;
        float dx      = MU_MAX(1e-5f, pts[k + 1][0] - pts[k][0]);
        float t       = MU_CLAMP((x - pts[k][0]) / dx, 0.0f, 1.0f);
        w->heights[i] = pts[k][1] + (pts[k + 1][1] - pts[k][1]) * t;
    }

    int      rad = MU_MAX(1, (int)(smooth_r / w->cell + 0.5f));
    float   *tmp = malloc(span * sizeof(float));
    uint32_t s0  = i0 + (i0 > 0u ? (uint32_t)rad : 0u);
    if (s0 > i1)
        s0 = i1;
    for (int pass = 0; pass < 3; pass++) {
        for (uint32_t i = s0; i <= i1; i++) {
            float acc = 0.0f;
            for (int o = -rad; o <= rad; o++) {
                int idx = (int)i + o;
                if (idx < 0)
                    idx = 0;
                if (idx >= (int)w->cpu_nx)
                    idx = (int)w->cpu_nx - 1;
                acc += w->heights[idx];
            }
            tmp[i - i0] = acc / (float)(2 * rad + 1);
        }
        for (uint32_t i = s0; i <= i1; i++) {
            w->heights[i] = tmp[i - i0];
        }
    }
    free(tmp);

    for (uint32_t i = i0; i <= i1; i++) {
        uint32_t il = i > 0u ? i - 1u : 0u;
        uint32_t ir = i + 1u < w->cpu_nx ? i + 1u : w->cpu_nx - 1u;
        float    sl = (w->heights[ir] - w->heights[il]) / (2.0f * w->cell);
        float    cs = 1.0f / sqrtf(1.0f + sl * sl);
        for (uint32_t j = 0; j < w->ny; j++) {
            float    f   = (w->heights[i] - (float)j * w->cell) * cs;
            uint32_t idx = j * w->cpu_nx + i;
            w->wall[idx] = f;
            w->back[idx] = f;
        }
    }
}

static void eval_tube(const World *w, const float (*pts)[3], uint32_t count, float k_pad, bool carve, bool open,
                      float k) {
    float    sub[512][3];
    uint32_t sub_n = 0;
    if (count == 1) {
        sub[0][0] = pts[0][0];
        sub[0][1] = pts[0][1];
        sub[0][2] = pts[0][2];
        sub_n     = 1;
    } else {
        for (uint32_t i = 0; i + 1 < count; i++) {
            const float *p0      = pts[i > 0 ? i - 1 : 0];
            const float *p1      = pts[i];
            const float *p2      = pts[i + 1];
            const float *p3      = pts[i + 2 < count ? i + 2 : count - 1];
            float        seg_len = hypotf(p2[0] - p1[0], p2[1] - p1[1]);
            int          steps   = MU_CLAMP((int)(seg_len / 18.0f) + 1, 1, 16);
            for (int s = 0; s < steps && sub_n < 510; s++) {
                float t  = (float)s / (float)steps;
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
        x0 = MU_MIN(x0, sub[s][0] - sub[s][2]);
        x1 = MU_MAX(x1, sub[s][0] + sub[s][2]);
        y0 = MU_MIN(y0, sub[s][1] - sub[s][2]);
        y1 = MU_MAX(y1, sub[s][1] + sub[s][2]);
    }
    float margin = k_pad + 14.0f;
    float xb     = cpu_x0(w);
    int   i0     = MU_CLAMP((int)floorf((x0 - margin - xb) * w->inv_cell), 0, (int)w->cpu_nx - 1);
    int   i1     = MU_CLAMP((int)ceilf((x1 + margin - xb) * w->inv_cell), 0, (int)w->cpu_nx - 1);
    int   j0     = MU_CLAMP((int)floorf((y0 - margin) * w->inv_cell), 0, (int)w->ny - 1);
    int   j1     = MU_CLAMP((int)ceilf((y1 + margin) * w->inv_cell), 0, (int)w->ny - 1);

    for (int j = j0; j <= j1; j++) {
        float py = (float)j * w->cell;
        for (int i = i0; i <= i1; i++) {
            float px   = xb + (float)i * w->cell;
            float best = 1e6f;
            if (sub_n == 1) {
                best = hypotf(px - sub[0][0], py - sub[0][1]) - sub[0][2];
            } else {
                for (uint32_t s = 0; s + 1 < sub_n; s++) {
                    float ax = sub[s][0], ay = sub[s][1], ra = sub[s][2];
                    float dx = sub[s + 1][0] - ax, dy = sub[s + 1][1] - ay, rb = sub[s + 1][2];
                    float l2 = dx * dx + dy * dy;
                    float t  = l2 > 1e-6f ? MU_CLAMP(((px - ax) * dx + (py - ay) * dy) / l2, 0.0f, 1.0f) : 0.0f;
                    float d  = hypotf(px - (ax + dx * t), py - (ay + dy * t)) - (ra + (rb - ra) * t);
                    if (d < best)
                        best = d;
                }
            }
            if (best > k + 12.0f)
                continue;
            uint32_t idx = (uint32_t)j * w->cpu_nx + (uint32_t)i;
            if (carve) {
                w->wall[idx] = mu_smax_f(w->wall[idx], -best, k);
                if (open)
                    w->back[idx] = mu_smax_f(w->back[idx], -best, k);
            } else {
                w->wall[idx] = mu_smin_f(w->wall[idx], best, k);
                w->back[idx] = mu_smin_f(w->back[idx], best, k);
            }
        }
    }
}

void world_add_tube_range(World *w, const float (*pts)[3], uint32_t count, float k) {
    eval_tube(w, pts, count, k, false, false, k);
}

void world_carve_tube_range(World *w, const float (*pts)[3], uint32_t count, float k, bool open) {
    eval_tube(w, pts, count, k, true, open, k);
}

static void ensure_gpu_images(Gpu *g, World *w) {
    if (!HANDLE_VALID(w->sdf_chunks[0])) {
        for (uint32_t i = 0; i < WORLD_CHUNKS; i++) {
            w->sdf_chunks[i] = image_create(g, &(ImageDesc){
                                                   .name   = "sdf_chunk",
                                                   .width  = WORLD_TEX_NX,
                                                   .height = w->ny,
                                                   .format = FMT_RG16F,
                                                   .usage  = IMG_SAMPLED | IMG_XFER_DST,
                                               });
        }
    }
    if (!HANDLE_VALID(w->pal_tex)) {
        w->pal_tex = image_create(g, &(ImageDesc){
                                         .name   = "palette",
                                         .width  = 256u,
                                         .height = 12u,
                                         .format = FMT_RGBA8_SRGB,
                                         .usage  = IMG_SAMPLED | IMG_XFER_DST,
                                     });
    }
    if (!HANDLE_VALID(w->wake_tex)) {
        w->wake_tex = image_create(g, &(ImageDesc){
                                          .name   = "wake",
                                          .width  = w->wake_w,
                                          .height = w->wake_h,
                                          .format = FMT_R8_UNORM,
                                          .usage  = IMG_SAMPLED | IMG_XFER_DST,
                                      });
    }
}

void world_upload_chunk(Gpu *g, World *w, uint32_t local_chunk) {
    if (!g || local_chunk >= WORLD_CHUNKS)
        return;
    ensure_gpu_images(g, w);
    uint32_t c0 = local_chunk * WORLD_CHUNK_CELLS;
    for (uint32_t j = 0; j < w->ny; j++) {
        uint32_t src_row = j * w->cpu_nx + c0;
        uint32_t dst_row = j * WORLD_TEX_NX;
        for (uint32_t i = 0; i < WORLD_TEX_NX; i++) {
            uint32_t idx                            = src_row + i;
            w->chunk_rg16f[(dst_row + i) * 2u + 0u] = f32_to_f16(w->wall[idx]);
            w->chunk_rg16f[(dst_row + i) * 2u + 1u] = f32_to_f16(w->back[idx]);
        }
    }
    uint32_t slot = (uint32_t)((w->chunk_idx + (uint64_t)local_chunk) % WORLD_CHUNKS);
    Upload  *u    = upload_begin(g);
    upload_image(u, SUB(w->sdf_chunks[slot]), (DataSpan){w->chunk_rg16f, (uint32_t)(WORLD_TEX_NX * w->ny * 4u)});
    upload_end(g, u);
}

void world_upload_pal(Gpu *g, World *w) {
    if (!g)
        return;
    ensure_gpu_images(g, w);
    BiomeProfile profs[WORLD_CHUNKS + 1u];
    for (uint32_t c = 0; c <= WORLD_CHUNKS; c++) {
        biome_profile(w->chunk_biomes[c], &profs[c]);
    }
    for (uint32_t i = 0; i < 256u; i++) {
        float    u = ((float)i + 0.5f) / 256.0f * (float)WORLD_CHUNKS;
        uint32_t k = (uint32_t)u;
        if (k >= WORLD_CHUNKS)
            k = WORLD_CHUNKS - 1u;
        float t = MU_CLAMP(u - (float)k, 0.0f, 1.0f);
        t       = t * t * (3.0f - 2.0f * t);
        for (uint32_t r = 0; r < 12u; r++) {
            uint32_t o = (r * 256u + i) * 4u;
            for (int c = 0; c < 3; c++) {
                float a                      = profs[k].roles[r][c];
                float b                      = profs[k + 1u].roles[r][c];
                float v                      = a + (b - a) * t;
                w->pal_rgba[o + (uint32_t)c] = (uint8_t)MU_CLAMP((int)(mu_linear_to_srgb_f(v) * 255.0f + 0.5f), 0, 255);
            }
            w->pal_rgba[o + 3u] = 255u;
        }
    }
    Upload *u = upload_begin(g);
    upload_image(u, SUB(w->pal_tex), (DataSpan){w->pal_rgba, 256u * 12u * 4u});
    upload_end(g, u);
}

void world_upload_wake(Gpu *g, World *w, float dt, bool force) {
#ifdef DAWN_MOBILE
    (void)g;
    (void)w;
    (void)dt;
    (void)force;
    return;
#else
    if (!g)
        return;
    ensure_gpu_images(g, w);
    w->wake_timer += dt;
    if (!force && (!w->wake_dirty || w->wake_timer < 0.045f))
        return;
    Upload *u = upload_begin(g);
    upload_image(u, SUB(w->wake_tex), (DataSpan){w->wake, w->wake_w * w->wake_h});
    upload_end(g, u);
    w->wake_dirty = false;
    w->wake_timer = 0.0f;
#endif
}

void world_shift_window(World *w) {
    uint32_t shift_cols = WORLD_CHUNK_CELLS;
    uint32_t keep_cols  = w->cpu_nx - shift_cols;
    memmove(w->heights, w->heights + shift_cols, keep_cols * sizeof(float));
    for (uint32_t j = 0; j < w->ny; j++) {
        float *rw = w->wall + (size_t)j * w->cpu_nx;
        float *rb = w->back + (size_t)j * w->cpu_nx;
        memmove(rw, rw + shift_cols, keep_cols * sizeof(float));
        memmove(rb, rb + shift_cols, keep_cols * sizeof(float));
    }

    uint32_t wake_shift = (uint32_t)(WORLD_CHUNK_W / (float)w->wake_cell);
    uint32_t wake_keep  = w->wake_w - wake_shift;
#ifndef DAWN_MOBILE
    // Mobile disables the wake light entirely (stamp/upload are no-ops), so
    // shifting its backing store is pure bandwidth on the frame thread.
    for (uint32_t j = 0; j < w->wake_h; j++) {
        uint8_t *rk = w->wake + (size_t)j * w->wake_w;
        memmove(rk, rk + wake_shift, wake_keep);
        memset(rk + wake_keep, 0, wake_shift);
    }
#else
    (void)wake_keep;
#endif
    for (uint32_t i = 0; i < WORLD_CHUNKS + 1u; i++) {
        w->chunk_biomes[i] = w->chunk_biomes[i + 1u];
    }
    w->win_x0 += WORLD_CHUNK_W;
    w->chunk_idx++;
    w->wake_dirty = true;
}

bool world_stamp_wake(World *w, float x, float y, float r, float soft) {
#ifdef DAWN_MOBILE
    (void)w;
    (void)x;
    (void)y;
    (void)r;
    (void)soft;
    return false;
#else
    uint32_t c = w->wake_cell, W = w->wake_w, H = w->wake_h;
    float    lx      = x - w->win_x0;
    int      i0      = MU_CLAMP((int)floorf((lx - r) / (float)c), 0, (int)W - 1);
    int      i1      = MU_CLAMP((int)ceilf((lx + r) / (float)c), 0, (int)W - 1);
    int      j0      = MU_CLAMP((int)floorf((y - r) / (float)c), 0, (int)H - 1);
    int      j1      = MU_CLAMP((int)ceilf((y + r) / (float)c), 0, (int)H - 1);
    bool     changed = false;
    for (int j = j0; j <= j1; j++) {
        float dy = ((float)j + 0.5f) * (float)c - y;
        for (int i = i0; i <= i1; i++) {
            float dx = ((float)i + 0.5f) * (float)c - lx;
            float d  = sqrtf(dx * dx + dy * dy);
            if (d >= r)
                continue;
            int      iv = (int)(((r - d) / soft) * 255.0f);
            uint8_t  v  = (uint8_t)MU_MIN(255, MU_MAX(0, iv));
            uint32_t k  = (uint32_t)j * W + (uint32_t)i;
            if (v > w->wake[k]) {
                w->wake[k] = v;
                changed    = true;
            }
        }
    }
    if (changed)
        w->wake_dirty = true;
    return changed;
#endif
}

float world_wake_at(const World *w, float x, float y) {
    int i = MU_CLAMP((int)((x - w->win_x0) / (float)w->wake_cell), 0, (int)w->wake_w - 1);
    int j = MU_CLAMP((int)(y / (float)w->wake_cell), 0, (int)w->wake_h - 1);
    return (float)w->wake[(uint32_t)j * w->wake_w + (uint32_t)i] / 255.0f;
}

float world_sdf(const World *w, float x, float y) {
    float    gx = MU_CLAMP((x - cpu_x0(w)) * w->inv_cell, 0.0f, (float)w->cpu_nx - 1.001f);
    float    gy = MU_CLAMP(y * w->inv_cell, 0.0f, (float)w->ny - 1.001f);
    uint32_t i = (uint32_t)gx, j = (uint32_t)gy;
    float    fx = gx - (float)i, fy = gy - (float)j;
    uint32_t o = j * w->cpu_nx + i;
    float    a = w->wall[o] + (w->wall[o + 1u] - w->wall[o]) * fx;
    float    b = w->wall[o + w->cpu_nx] + (w->wall[o + w->cpu_nx + 1u] - w->wall[o + w->cpu_nx]) * fx;
    return a + (b - a) * fy;
}

void world_grad(const World *w, float x, float y, float *nx, float *ny) {
    float e  = 2.0f;
    float gx = world_sdf(w, x + e, y) - world_sdf(w, x - e, y);
    float gy = world_sdf(w, x, y + e) - world_sdf(w, x, y - e);
    float l  = sqrtf(gx * gx + gy * gy);
    if (l > 1e-5f) {
        *nx = gx / l;
        *ny = gy / l;
    } else {
        *nx = 0.0f;
        *ny = -1.0f;
    }
}

float world_height_at(const World *w, float x) {
    float    gx = MU_CLAMP((x - cpu_x0(w)) * w->inv_cell, 0.0f, (float)w->cpu_nx - 1.001f);
    uint32_t i  = (uint32_t)gx;
    float    f  = gx - (float)i;
    return w->heights[i] + (w->heights[i + 1u] - w->heights[i]) * f;
}

float world_floor_y(const World *w, float x, float y) {
    float yy = y;
    for (int i = 0; i < 500 && world_sdf(w, x, yy) > 0.0f; i++)
        yy += 3.0f;
    return yy;
}

float world_ceil_y(const World *w, float x, float y) {
    float yy = y;
    for (int i = 0; i < 500 && world_sdf(w, x, yy) > 0.0f; i++)
        yy -= 3.0f;
    return yy;
}

bool world_in_cave(const World *w, float x, float y) {
    float    gx = MU_CLAMP((x - cpu_x0(w)) * w->inv_cell, 0.0f, (float)w->cpu_nx - 1.001f);
    float    gy = MU_CLAMP(y * w->inv_cell, 0.0f, (float)w->ny - 1.001f);
    uint32_t o  = (uint32_t)gy * w->cpu_nx + (uint32_t)gx;
    return w->wall[o] > 4.0f && w->back[o] < -4.0f;
}

/* ============================================================
 * 5. SOFT-BODY PHYSICS & MOVEMENT MODEL
 * ============================================================ */

#define PH_G            1660.0f
#define PH_R1           24.0f
#define PH_RP           3.0f
#define PH_K_SHAPE      0.082f
#define PH_K_EDGE       0.66f
#define PH_K_AREA       0.95f
#define PH_AIR_DRAG     0.15f
#define PH_CRUISE_NORM  545.0f
#define PH_CRUISE_EMBER 635.0f
#define PH_CRUISE_STONE 465.0f
#define PH_SOFT_FALL    880.0f
#define PH_DIVE_FALL    1040.0f
#define PH_BOUNCE_CAP   780.0f
#define PH_JUMP_MIN     610.0f
#define PH_JUMP_MAX     845.0f
#define PH_COYOTE_TIME  0.14f
#define PH_ITERS        4
#define PH_MAX_TILT     0.46f

void physics_init(Physics *ph, World *w) {
    memset(ph, 0, sizeof *ph);
    ph->world   = w;
    ph->next_id = 1;
}

Body *physics_add(Physics *ph, int count, float x, float y, float vx, float vy, float scale) {
    if (ph->body_count >= MAX_BODIES)
        return NULL;
    Body *b = &ph->bodies[ph->body_count++];
    memset(b, 0, sizeof *b);
    b->id         = ph->next_id++;
    b->count      = count;
    b->R          = PH_R1 * sqrtf((float)count);
    int n         = (int)roundf(11.0f + 4.2f * sqrtf((float)count));
    b->n          = MU_CLAMP(n, 14, 30);
    b->s          = scale;
    b->air_jumps  = 1;
    b->coyote_t   = 0.0f;
    b->move_state = MOVE_AIRBORNE;
    for (int i = 0; i < b->n; i++) {
        float a  = ((float)i / (float)b->n) * TAU_F;
        float ca = cosf(a), sa = sinf(a);
        b->rx[i] = ca * b->R;
        b->ry[i] = sa * b->R;
        b->rm[i] = 0.95f / powf(powf(fabsf(ca), 3.2f) + powf(fabsf(sa), 3.2f), 1.0f / 3.2f);
        b->px[i] = b->ox[i] = x + b->rx[i] * scale;
        b->py[i] = b->oy[i] = y + b->ry[i] * scale;
        b->vx[i]            = vx;
        b->vy[i]            = vy;
    }
    b->L0 = 2.0f * b->R * sinf(PI_F / (float)b->n);
    b->A0 = 0.5f * (float)b->n * b->R * b->R * sinf(TAU_F / (float)b->n);
    b->cx = b->pcx = x;
    b->cy = b->pcy = y;
    b->vx_avg      = vx;
    b->vy_avg      = vy;
    b->cnx         = 0.0f;
    b->cny         = -1.0f;
    return b;
}

Body *physics_leader(Physics *ph) {
    Body *best = NULL;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (!b->dead && !b->bubble && (!best || b->count > best->count))
            best = b;
    }
    return best ? best : (ph->body_count ? &ph->bodies[0] : NULL);
}

int physics_total(const Physics *ph) {
    int t = 0;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        if (!ph->bodies[i].dead)
            t += ph->bodies[i].count;
    }
    return t;
}

bool physics_jump(Physics *ph, float power, float mult) {
    bool  did      = false;
    float p        = MU_CLAMP(power * mult, 0.0f, 1.0f);
    float imp_base = (PH_JUMP_MIN + (PH_JUMP_MAX - PH_JUMP_MIN) * p) *
                     (ph->form == FORM_PUFF ? 1.12f : (ph->form == FORM_STONE ? 0.88f : 1.0f));
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (b->dead || b->bubble)
            continue;
        bool can_ground = (b->coyote_t > 0.0f);
        bool can_swim   = (b->wet > 0.25f && b->swim_cd <= 0.0f);
        if (!can_ground && !can_swim)
            continue;
        float jx = can_ground ? (b->cnx * 0.22f) : (sinf(ph->tilt) * 0.30f);
        float jy = -1.0f;
        float jl = hypotf(jx, jy);
        jx /= jl;
        jy /= jl;
        float imp      = can_swim ? (imp_base * 0.76f) : imp_base;
        float carry_vx = b->vx_avg;
        for (int k = 0; k < b->n; k++) {
            /* Preserve horizontal momentum cleanly while snapping vertical velocity for crisp height */
            b->vx[k] = carry_vx + jx * imp * 0.65f + (b->vx[k] - carry_vx) * 0.5f;
            b->vy[k] = jy * imp;
        }
        b->air      = 0.16f;
        b->coyote_t = 0.0f;
        b->ground_t = 0.0f;
        b->dive_cd  = 0.0f;
        if (can_swim)
            b->swim_cd = 0.22f;
        b->jump_hold_t = 0.24f;
        b->flutter_cd  = 0.12f;
        b->sq          = -0.36f;
        b->sq_v        = -4.5f;
        b->move_state  = MOVE_AIRBORNE;
        did            = true;
    }
    if (did)
        ph->ev_jumped = true;
    return did;
}

bool physics_press_hop(Physics *ph) {
    ph->jump_buffer = 0.14f;
    ph->hop_held    = true;
    if (physics_jump(ph, 0.34f, 1.0f)) {
        ph->jump_buffer = 0.0f;
        return true;
    }
    bool  fluttered = false;
    float form_mult = (ph->form == FORM_PUFF) ? 1.18f : (ph->form == FORM_STONE ? 0.80f : 1.0f);
    float steer     = MU_CLAMP(ph->tilt / PH_MAX_TILT, -1.0f, 1.0f);
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (b->dead || b->bubble || b->air_jumps <= 0 || b->flutter_cd > 0.0f)
            continue;
        b->air_jumps--;
        b->flutter_cd   = 0.14f;
        b->jump_hold_t  = 0.16f;
        b->dive_cd      = 0.0f;
        float target_vy = -545.0f * form_mult;
        float nudge_x   = steer * 205.0f;
        for (int k = 0; k < b->n; k++) {
            float nvx = b->vx[k] + nudge_x;
            /* Keep lateral velocity comfortably inside cruise envelope during flutter */
            if (fabsf(nvx) > 540.0f)
                nvx = copysignf(540.0f + (fabsf(nvx) - 540.0f) * 0.45f, nvx);
            b->vx[k] = nvx;
            b->vy[k] = fminf(b->vy[k] * 0.20f, 0.0f) + target_vy;
        }
        b->sq         = -0.34f;
        b->sq_v       = -4.2f;
        b->move_state = (ph->form == FORM_PUFF) ? MOVE_GLIDING : MOVE_AIRBORNE;
        fluttered     = true;
    }
    if (fluttered) {
        ph->jump_buffer  = 0.0f;
        ph->ev_fluttered = true;
    }
    return fluttered;
}

void physics_hold_hop(Physics *ph, float dt, bool held) {
    (void)dt;
    ph->hop_held = held;
    if (!held) {
        for (uint32_t i = 0; i < ph->body_count; i++) {
            Body *b = &ph->bodies[i];
            if (!b->dead && !b->bubble)
                b->jump_hold_t = 0.0f;
        }
    }
}

void physics_dive(Physics *ph) {
    ph->dive_req = true;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (b->dead || b->bubble)
            continue;
        if (b->contacts == 0 && b->air > 0.05f && b->wet < 0.25f) {
            b->dive_cd     = 0.55f;
            b->jump_hold_t = 0.0f;
            for (int k = 0; k < b->n; k++) {
                b->vy[k] = fminf(fmaxf(b->vy[k], 240.0f) + 380.0f, 820.0f);
                b->vx[k] *= 0.80f;
            }
            b->sq         = -0.38f;
            b->sq_v       = -3.8f;
            b->move_state = MOVE_DIVING;
        }
    }
}

void physics_split_all(Physics *ph) {
    uint32_t orig_n = ph->body_count;
    bool     did    = false;
    for (uint32_t bi = 0; bi < orig_n; bi++) {
        Body *b = &ph->bodies[bi];
        if (b->dead || b->bubble || b->count <= 1)
            continue;
        int   n  = b->count;
        float cx = b->cx, cy = b->cy, vx = b->vx_avg, vy = b->vy_avg;
        b->dead = true;
        for (int k = 0; k < n && ph->body_count < MAX_BODIES; k++) {
            float a  = ((float)k / (float)n) * TAU_F - PI_F * 0.5f;
            float ox = cosf(a) * b->R * 0.55f;
            float oy = sinf(a) * b->R * 0.55f;
            Body *nb =
                physics_add(ph, 1, cx + ox, cy + oy, vx + cosf(a) * 165.0f, vy + sinf(a) * 130.0f - 115.0f, 0.85f);
            if (nb) {
                nb->no_merge  = 0.45f;
                nb->air_jumps = b->air_jumps;
                nb->coyote_t  = b->coyote_t;
            }
        }
        did = true;
    }
    for (uint32_t i = 0; i < ph->body_count;) {
        if (ph->bodies[i].dead)
            ph->bodies[i] = ph->bodies[--ph->body_count];
        else
            i++;
    }
    if (did)
        ph->ev_split = true;
}

void physics_step(Physics *ph, float dt) {
    ph->time += dt;
    float steer = MU_CLAMP(ph->tilt / PH_MAX_TILT, -1.0f, 1.0f);

    for (uint32_t i = 0; i < ph->collider_count; i++) {
        ph->colliders[i].hit = false;
    }

    if (ph->jump_buffer > 0.0f) {
        ph->jump_buffer = fmaxf(0.0f, ph->jump_buffer - dt);
        if (physics_jump(ph, 0.36f, 1.0f)) {
            ph->jump_buffer = 0.0f;
        }
    }

    /* Gather pull */
    if (ph->gather && ph->body_count > 1) {
        for (uint32_t i = 0; i < ph->body_count; i++) {
            Body *b = &ph->bodies[i];
            if (b->dead || b->bubble)
                continue;
            Body *best = NULL;
            float bd   = 620.0f;
            for (uint32_t j = 0; j < ph->body_count; j++) {
                if (i == j)
                    continue;
                Body *o = &ph->bodies[j];
                if (o->dead || o->bubble)
                    continue;
                float d = hypotf(o->cx - b->cx, o->cy - b->cy) - o->R - b->R;
                if (d < bd) {
                    bd   = d;
                    best = o;
                }
            }
            if (best) {
                float dx = best->cx - b->cx, dy = best->cy - b->cy;
                float l = fmaxf(hypotf(dx, dy), 1.0f);
                float w = (float)best->count / (float)(best->count + b->count);
                b->ax += (dx / l) * 2000.0f * w;
                b->ay += (dy / l) * 2000.0f * w;
            }
        }
    }

    /* Wind streams */
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b    = &ph->bodies[i];
        b->in_wind = fmaxf(0.0f, b->in_wind - dt * 3.0f);
        if (b->dead || b->bubble || (ph->form == FORM_STONE && ph->morph > 0.5f))
            continue;
        for (uint32_t wi = 0; wi < ph->wind_count; wi++) {
            const WindStream *ws = &ph->winds[wi];
            if (!ws->carry_all && b->count > 1)
                continue;
            float best_d = ws->r, tx = 0.0f, ty = 0.0f;
            for (uint32_t s = 0; s + 1 < ws->pt_count; s++) {
                float ax = ws->pts[s][0], ay = ws->pts[s][1];
                float ex = ws->pts[s + 1][0] - ax, ey = ws->pts[s + 1][1] - ay;
                float l2 = ex * ex + ey * ey;
                float t  = l2 > 1e-6f ? MU_CLAMP(((b->cx - ax) * ex + (b->cy - ay) * ey) / l2, 0.0f, 1.0f) : 0.0f;
                float dx = b->cx - (ax + ex * t), dy = b->cy - (ay + ey * t);
                float d = hypotf(dx, dy);
                if (d < best_d) {
                    best_d  = d;
                    float l = fmaxf(hypotf(ex, ey), 1.0f);
                    tx      = ex / l;
                    ty      = ey / l;
                }
            }
            if (best_d < ws->r) {
                float str       = (1.0f - best_d / ws->r);
                b->in_wind      = fmaxf(b->in_wind, str);
                float target_wx = tx * ws->speed;
                float target_wy = ty * ws->speed - 240.0f;
                b->ax += (target_wx - b->vx_avg) * 4.4f * str;
                b->ay += (target_wy - b->vy_avg) * 4.4f * str - 380.0f * str;
            }
        }
    }

    float min_x_guard = ph->world->win_x0 + 64.0f;
    float base_cruise =
        (ph->form == FORM_EMBER) ? PH_CRUISE_EMBER : (ph->form == FORM_STONE ? PH_CRUISE_STONE : PH_CRUISE_NORM);

    /* Integrate each body */
    for (uint32_t bi = 0; bi < ph->body_count; bi++) {
        Body *b = &ph->bodies[bi];
        if (b->dead)
            continue;
        b->age += dt;
        if (b->no_merge > 0.0f)
            b->no_merge = fmaxf(0.0f, b->no_merge - dt);
        if (b->bounce_cd > 0.0f)
            b->bounce_cd = fmaxf(0.0f, b->bounce_cd - dt);
        if (b->swim_cd > 0.0f)
            b->swim_cd = fmaxf(0.0f, b->swim_cd - dt);
        if (b->hurt_cd > 0.0f)
            b->hurt_cd = fmaxf(0.0f, b->hurt_cd - dt);
        if (b->flutter_cd > 0.0f)
            b->flutter_cd = fmaxf(0.0f, b->flutter_cd - dt);
        if (b->dive_cd > 0.0f)
            b->dive_cd = fmaxf(0.0f, b->dive_cd - dt);
        if (b->coyote_t > 0.0f)
            b->coyote_t = fmaxf(0.0f, b->coyote_t - dt);
        if (b->jump_hold_t > 0.0f && ph->hop_held) {
            b->jump_hold_t = fmaxf(0.0f, b->jump_hold_t - dt);
        }
        b->s += (1.0f - b->s) * fminf(1.0f, dt * 11.0f);

        bool on_ice = false;
        for (uint32_t si = 0; si < ph->slick_count; si++) {
            const SlickZone *sz = &ph->slicks[si];
            if (b->cx >= sz->x0 && b->cx <= sz->x1 && b->cy >= sz->y0 && b->cy <= sz->y1) {
                on_ice = true;
                break;
            }
        }
        float cruise = on_ice ? (base_cruise * 1.18f) : base_cruise;

        /* Water submergence + directional water currents */
        b->wet        = 0.0f;
        float flow_vx = 0.0f;
        for (uint32_t wi = 0; wi < ph->water_count; wi++) {
            const WaterPool *wp = &ph->waters[wi];
            if (b->cx < wp->x0 || b->cx > wp->x1 || b->cy > wp->y1)
                continue;
            float sub = MU_CLAMP((b->cy + b->R - wp->y) / (2.0f * b->R), 0.0f, 1.0f);
            if (sub > b->wet) {
                b->wet  = sub;
                flow_vx = wp->flow_vx;
            }
        }

        /* Gravity shaping: crisp variable jump height, distinct Puff glide, punchy Dive */
        float grav_y_mult = 1.0f;
        if (b->wet > 0.25f) {
            grav_y_mult = 0.85f;
        } else if (b->dive_cd > 0.0f && b->contacts == 0) {
            grav_y_mult = 2.55f;
        } else if (ph->form == FORM_PUFF) {
            grav_y_mult = (b->vy_avg > 0.0f) ? 0.36f : 0.62f;
        } else if (ph->form == FORM_STONE) {
            grav_y_mult = 1.48f;
        } else if (b->vy_avg < -60.0f) {
            grav_y_mult = (ph->hop_held && b->jump_hold_t > 0.0f) ? 0.56f : 1.88f;
        } else if (b->vy_avg > 30.0f) {
            grav_y_mult = 1.24f;
        }

        float bx_acc = b->ax;
        float by_acc = PH_G * grav_y_mult + b->ay;
        b->ax = b->ay = 0.0f;

        if (b->wet > 0.0f) {
            float buoy = (b->count == 1 && ph->form != FORM_STONE) ? 1.44f : 0.44f;
            by_acc -= PH_G * buoy * b->wet;
            bx_acc += (flow_vx - b->vx_avg) * 3.8f * b->wet;
            b->air_jumps = 1;
        }

        /* Controlled speed-tapered drive + asymptotic overspeed damping (no hard clamping) */
        if (b->contacts > 0) {
            float tx = -b->cny, ty = b->cnx;
            float tl = fmaxf(hypotf(tx, ty), 1e-4f);
            tx /= tl;
            ty /= tl;
            float vt        = b->vx_avg * tx + b->vy_avg * ty;
            float target_vt = steer * cruise;
            float dv        = target_vt - vt;
            bool  reversing = (steer * vt < -30.0f) && (fabsf(steer) > 0.06f);
            float gain      = on_ice ? (reversing ? 5.8f : 3.2f) : (reversing ? 12.0f : 7.6f);
            if (fabsf(steer) > 0.03f) {
                /* Snappy launch acceleration off standstill, gently tapering past cruise */
                float head = (steer * vt > 0.0f) ? fmaxf(0.14f, 1.0f - (fabsf(vt) / (cruise * 1.18f)) * 0.78f) : 1.0f;
                bx_acc += tx * dv * gain * head;
                by_acc += ty * dv * gain * head * 0.45f;
            }
            /* Slope downhill gravity contribution capped gently so steep drops don't slingshot to infinity */
            float slope_sin = ty;
            bx_acc += tx * slope_sin * PH_G * 0.36f;
        } else {
            /* Crisp air steering toward comfortable air envelope */
            float air_target = steer * (cruise * 0.96f);
            float dv_air     = air_target - b->vx_avg;
            bool  reversing  = (steer * b->vx_avg < -25.0f) && (fabsf(steer) > 0.06f);
            float air_gain   = reversing ? 7.4f : (ph->form == FORM_PUFF ? 5.6f : 4.5f);
            if (fabsf(steer) > 0.03f) {
                bx_acc += dv_air * air_gain;
            } else {
                bx_acc += -b->vx_avg * 0.48f;
            }
        }

        /* Smooth asymptotic drag when speed exceeds comfortable envelope (preserves momentum feel!) */
        float hspd    = fabsf(b->vx_avg);
        float soft_vx = cruise * 1.08f;
        if (hspd > soft_vx && b->in_wind < 0.25f) {
            float excess = hspd - soft_vx;
            bx_acc -= copysignf(excess * 3.6f, b->vx_avg);
        }
        float vcap = (b->dive_cd > 0.0f) ? PH_DIVE_FALL : PH_SOFT_FALL;
        if (b->vy_avg > vcap) {
            by_acc -= (b->vy_avg - vcap) * 7.5f;
        }

        int   n    = b->n;
        float drag = expf(-(PH_AIR_DRAG + b->wet * 2.4f) * dt);
        for (int i = 0; i < n; i++) {
            b->ox[i] = b->px[i];
            b->oy[i] = b->py[i];
            b->vx[i] = (b->vx[i] + bx_acc * dt) * drag;
            b->vy[i] = (b->vy[i] + by_acc * dt) * drag;
            /* Emergency numerical runaway guard far outside normal play range */
            float sp = hypotf(b->vx[i], b->vy[i]);
            if (sp > 1650.0f) {
                float sc = 1650.0f / sp;
                b->vx[i] *= sc;
                b->vy[i] *= sc;
            }
            b->px[i] += b->vx[i] * dt;
            b->py[i] += b->vy[i] * dt;
            if (b->px[i] < min_x_guard) {
                b->px[i] = min_x_guard;
                if (b->vx[i] < 0.0f)
                    b->vx[i] = -b->vx[i] * 0.35f;
            }
        }

        float cx = 0.0f, cy = 0.0f;
        for (int i = 0; i < n; i++) {
            cx += b->px[i];
            cy += b->py[i];
        }
        cx /= (float)n;
        cy /= (float)n;

        /* Soft-body constraints */
        float k_stone = (ph->form == FORM_STONE) ? ph->morph : 0.0f;
        for (int it = 0; it < PH_ITERS; it++) {
            float L0 = b->L0 * b->s;
            for (int i = 0; i < n; i++) {
                int   j  = (i + 1) % n;
                float dx = b->px[j] - b->px[i], dy = b->py[j] - b->py[i];
                float d    = fmaxf(hypotf(dx, dy), 1e-4f);
                float diff = (d - L0) / d * 0.5f * PH_K_EDGE;
                b->px[i] += dx * diff;
                b->py[i] += dy * diff;
                b->px[j] -= dx * diff;
                b->py[j] -= dy * diff;
            }

            float area = 0.0f;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                area += b->px[i] * b->py[j] - b->px[j] * b->py[i];
            }
            area *= 0.5f;
            float target_area = b->A0 * b->s * b->s * (1.0f - b->squash * 0.12f);
            float perim       = L0 * (float)n;
            float da          = (target_area - area) / fmaxf(perim, 1.0f) * PH_K_AREA;
            for (int i = 0; i < n; i++) {
                int   ip = (i - 1 + n) % n, in = (i + 1) % n;
                float tx = b->px[in] - b->px[ip], ty = b->py[in] - b->py[ip];
                float tl = fmaxf(hypotf(tx, ty), 1.0f);
                b->px[i] += (ty / tl) * da;
                b->py[i] -= (tx / tl) * da;
            }

            cx = 0.0f;
            cy = 0.0f;
            for (int i = 0; i < n; i++) {
                cx += b->px[i];
                cy += b->py[i];
            }
            cx /= (float)n;
            cy /= (float)n;
            float ca = cosf(b->angle), sa = sinf(b->angle);
            float sx_s = b->s * (1.0f + b->squash * 0.34f);
            float sy_s = b->s * (1.0f - b->squash * 0.28f);
            for (int i = 0; i < n; i++) {
                float rmult = 1.0f + (b->rm[i] - 1.0f) * k_stone;
                float lx    = b->rx[i] * rmult * sx_s;
                float ly    = b->ry[i] * rmult * sy_s;
                float tx    = cx + (ca * lx - sa * ly);
                float ty    = cy + (sa * lx + ca * ly);
                b->px[i] += (tx - b->px[i]) * PH_K_SHAPE;
                b->py[i] += (ty - b->py[i]) * PH_K_SHAPE;
            }
        }

        /* World SDF & Collider collisions + Smooth Exponential Tangential Friction */
        bool  actively_rolling = (fabsf(steer) > 0.06f) && ((b->vx_avg * steer) > -40.0f);
        float tang_drag        = on_ice ? 0.28f : (actively_rolling ? 2.4f : 7.2f);
        float tang_keep        = expf(-tang_drag * dt);

        b->contacts  = 0;
        b->impact    = 0.0f;
        float sum_nx = 0.0f, sum_ny = 0.0f;
        for (int i = 0; i < n; i++) {
            float d = world_sdf(ph->world, b->px[i], b->py[i]) - PH_RP;
            if (d < 0.0f) {
                float nx, ny;
                world_grad(ph->world, b->px[i], b->py[i], &nx, &ny);
                b->px[i] -= nx * d;
                b->py[i] -= ny * d;
                float vn = b->vx[i] * nx + b->vy[i] * ny;
                if (vn < 0.0f) {
                    if (-vn > b->impact)
                        b->impact = -vn;
                    float rest = (ph->form == FORM_STONE) ? 0.04f : 0.10f;
                    b->vx[i] -= (1.0f + rest) * vn * nx;
                    b->vy[i] -= (1.0f + rest) * vn * ny;
                }
                float tx = -ny, ty = nx;
                float vt  = b->vx[i] * tx + b->vy[i] * ty;
                float nvt = vt * tang_keep;
                b->vx[i] += (nvt - vt) * tx;
                b->vy[i] += (nvt - vt) * ty;
                b->contacts++;
                sum_nx += nx;
                sum_ny += ny;
            }
            for (uint32_t ci = 0; ci < ph->collider_count; ci++) {
                Collider *c = &ph->colliders[ci];
                if (!c->active)
                    continue;
                float dx = b->px[i] - c->x, dy = b->py[i] - c->y;
                float rr = c->r + PH_RP;
                if (dx * dx + dy * dy < rr * rr) {
                    float dist = fmaxf(hypotf(dx, dy), 1e-4f);
                    float nx = dx / dist, ny = dy / dist;
                    float pen = rr - dist;
                    b->px[i] += nx * pen;
                    b->py[i] += ny * pen;
                    c->hit = true;
                    if (c->bounce > 0.0f && b->bounce_cd <= 0.0f) {
                        float bx_d    = (c->nx != 0.0f || c->ny != 0.0f) ? c->nx : nx;
                        float by_d    = (c->nx != 0.0f || c->ny != 0.0f) ? c->ny : ny;
                        float bspd    = fminf(c->bounce, PH_BOUNCE_CAP);
                        float carry_x = MU_CLAMP(b->vx_avg * 0.48f, -340.0f, 340.0f);
                        for (int k = 0; k < n; k++) {
                            b->vx[k] = bx_d * bspd + carry_x;
                            b->vy[k] = by_d * bspd;
                        }
                        b->bounce_cd  = 0.20f;
                        b->dive_cd    = 0.0f;
                        b->air_jumps  = 1;
                        b->coyote_t   = 0.0f;
                        b->sq         = -0.45f;
                        b->sq_v       = -5.0f;
                        b->move_state = MOVE_BOUNCING;
                    } else {
                        float rvx = b->vx[i] - c->carry_vx;
                        float rvy = b->vy[i] - c->carry_vy;
                        float vn  = rvx * nx + rvy * ny;
                        if (vn < 0.0f) {
                            if (-vn > b->impact)
                                b->impact = -vn;
                            rvx -= 1.06f * vn * nx;
                            rvy -= 1.06f * vn * ny;
                        }
                        float tx = -ny, ty = nx;
                        float rvt  = rvx * tx + rvy * ty;
                        float nrvt = rvt * tang_keep;
                        rvx += (nrvt - rvt) * tx;
                        rvy += (nrvt - rvt) * ty;
                        b->vx[i] = rvx + c->carry_vx;
                        b->vy[i] = rvy + c->carry_vy;
                    }
                    b->contacts++;
                    sum_nx += nx;
                    sum_ny += ny;
                }
            }
        }

        b->pcx     = b->cx;
        b->pcy     = b->cy;
        cx         = 0.0f;
        cy         = 0.0f;
        float vx_s = 0.0f, vy_s = 0.0f;
        for (int i = 0; i < n; i++) {
            cx += b->px[i];
            cy += b->py[i];
            vx_s += b->vx[i];
            vy_s += b->vy[i];
        }
        b->cx     = cx / (float)n;
        b->cy     = cy / (float)n;
        b->vx_avg = vx_s / (float)n;
        b->vy_avg = vy_s / (float)n;
        b->angle += (b->vx_avg / fmaxf(b->R, 12.0f)) * dt;

        if (b->contacts > 0) {
            float nl = fmaxf(hypotf(sum_nx, sum_ny), 1e-4f);
            b->cnx += (sum_nx / nl - b->cnx) * fminf(1.0f, dt * 20.0f);
            b->cny += (sum_ny / nl - b->cny) * fminf(1.0f, dt * 20.0f);
            if (b->cny < -0.25f) {
                b->air_jumps = 1;
                b->coyote_t  = PH_COYOTE_TIME;
            }
            b->dive_cd = 0.0f;
            if (b->air > 0.10f && b->impact > 210.0f) {
                float imp01 = MU_CLAMP((b->impact - 210.0f) / 620.0f, 0.0f, 1.0f);
                b->sq       = fmaxf(b->sq, imp01 * 0.46f);
                b->sq_v += imp01 * 6.8f;
                ph->ev_landed     = true;
                ph->ev_land_speed = fmaxf(ph->ev_land_speed, b->impact);
            }
            b->air = 0.0f;
            b->ground_t += dt;
        } else {
            b->air += dt;
            b->ground_t = 0.0f;
        }

        /* Explicit physical MoveState assignment */
        if (b->wet > 0.25f) {
            b->move_state = MOVE_UNDERWATER;
        } else if (b->contacts > 0) {
            b->move_state = (fabsf(b->vx_avg) > 48.0f) ? MOVE_ROLLING : MOVE_GROUNDED;
        } else if (b->dive_cd > 0.0f) {
            b->move_state = MOVE_DIVING;
        } else if (b->bounce_cd > 0.05f && b->vy_avg < -120.0f) {
            b->move_state = MOVE_BOUNCING;
        } else if ((ph->form == FORM_PUFF && b->vy_avg > -40.0f) || b->in_wind > 0.25f) {
            b->move_state = MOVE_GLIDING;
        } else {
            b->move_state = MOVE_AIRBORNE;
        }

        float sq_acc = -240.0f * b->sq - 14.0f * b->sq_v;
        b->sq_v += sq_acc * dt;
        b->sq = MU_CLAMP(b->sq + b->sq_v * dt, -0.5f, 0.55f);
        b->gnd += ((b->contacts > 0 ? 1.0f : 0.0f) - b->gnd) * fminf(1.0f, dt * 14.0f);
    }

    /* Body-to-body soft separation & merging */
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *a = &ph->bodies[i];
        if (a->dead || a->bubble)
            continue;
        for (uint32_t j = i + 1; j < ph->body_count; j++) {
            Body *b = &ph->bodies[j];
            if (b->dead || b->bubble)
                continue;
            float dx = b->cx - a->cx, dy = b->cy - a->cy;
            float rr = a->R + b->R;
            float d2 = dx * dx + dy * dy;
            if (d2 < rr * rr * 0.96f) {
                if ((ph->gather || (a->no_merge <= 0.0f && b->no_merge <= 0.0f && d2 < rr * rr * 0.52f))) {
                    int   total = a->count + b->count;
                    float wa = (float)a->count / (float)total, wb = (float)b->count / (float)total;
                    float nx  = a->cx * wa + b->cx * wb;
                    float ny  = a->cy * wa + b->cy * wb;
                    float nvx = a->vx_avg * wa + b->vx_avg * wb;
                    float nvy = a->vy_avg * wa + b->vy_avg * wb;
                    a->dead   = true;
                    b->dead   = true;
                    Body *m   = physics_add(ph, total, nx, ny, nvx, nvy, 1.08f);
                    if (m) {
                        m->air_jumps = MU_MAX(a->air_jumps, b->air_jumps);
                        m->coyote_t  = fmaxf(a->coyote_t, b->coyote_t);
                    }
                    ph->ev_merged = true;
                    break;
                } else {
                    float d    = fmaxf(hypotf(dx, dy), 1.0f);
                    float push = (rr - d) * 0.35f;
                    float px = (dx / d) * push, py = (dy / d) * push;
                    for (int k = 0; k < a->n; k++) {
                        a->px[k] -= px;
                        a->py[k] -= py;
                    }
                    for (int k = 0; k < b->n; k++) {
                        b->px[k] += px;
                        b->py[k] += py;
                    }
                }
            }
        }
    }

    for (uint32_t i = 0; i < ph->body_count;) {
        if (ph->bodies[i].dead)
            ph->bodies[i] = ph->bodies[--ph->body_count];
        else
            i++;
    }
}

/* ============================================================
 * 6. SOFT-BODY BLOB VISUALIZER, STALK & EXPRESSIONS
 * ============================================================ */

#define BLOB_SUB  4
#define BLOB_SKIN 4.4f

static void emit_sprite_face(SpriteRec *arr, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp, float x, float y,
                             float w, float h, float rot, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp)
        return;
    arr[(*cnt)++] = (SpriteRec){
        .pos_size   = {x, y, w, h},
        .anchor_rot = {sp->ax, sp->ay, rot, 0.0f},
        .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
        .color      = {r, g, b, a},
        .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
    };
}

static BlobVisState *find_or_add_state(Blobs *b, uint32_t body_id, float cx, float cy) {
    for (uint32_t i = 0; i < b->count; i++) {
        if (b->states[i].body_id == body_id) {
            b->states[i].seen_frame = b->frame;
            return &b->states[i];
        }
    }
    if (b->count >= MAX_BODIES)
        return &b->states[0];
    BlobVisState *s = &b->states[b->count++];
    memset(s, 0, sizeof *s);
    s->body_id    = body_id;
    s->seen_frame = b->frame;
    s->tx         = cx;
    s->ty         = cy - 26.0f;
    s->ax         = cx;
    s->ay         = cy - 16.0f;
    s->blink      = 2.0f + (float)(body_id % 5) * 0.7f;
    return s;
}

void blobs_init(Blobs *b) { memset(b, 0, sizeof *b); }

void blobs_update_and_build(Blobs *b, const Physics *ph, const World *w, const Assets *as, float alpha, float dt,
                            float time, float form_k, bool asleep, BlobVert *out_verts, uint32_t *out_vert_count,
                            uint32_t max_verts, SpriteRec *out_faces, uint32_t *out_face_count, uint32_t max_faces) {
    (void)w;
    b->frame++;
    uint32_t vc = 0, fc = 0;

    float ink_col[3];
    mu_hex_to_lin("#241638", ink_col);

    static const char *const AWAKE_TOP[3] = {"#FFE7A0", "#FFE08C", "#FFD9A0"};
    static const char *const AWAKE_BOT[3] = {"#FF926E", "#FF8478", "#FF7C93"};

    const AtlasSprite *sp_eye_open  = assets_find(as, "eye_open");
    const AtlasSprite *sp_eye_sleep = assets_find(as, "eye_sleep");
    const AtlasSprite *sp_eye_brace = assets_find(as, "eye_brace");
    const AtlasSprite *sp_eye_happy = assets_find(as, "eye_happy");
    const AtlasSprite *sp_cheek     = assets_find(as, "cheek");
    const AtlasSprite *sp_mouth_sm  = assets_find(as, "mouth_smile");
    const AtlasSprite *sp_mouth_o   = assets_find(as, "mouth_o");
    const AtlasSprite *sp_glow      = assets_find(as, "soft_glow");
    const AtlasSprite *sp_petal     = assets_find(as, "spark_petal");

    for (uint32_t bi = 0; bi < ph->body_count; bi++) {
        const Body *bd = &ph->bodies[bi];
        if (bd->dead)
            continue;

        float         bx_c = bd->pcx + (bd->cx - bd->pcx) * alpha;
        float         by_c = bd->pcy + (bd->cy - bd->pcy) * alpha;
        BlobVisState *vs   = find_or_add_state(b, bd->id, bx_c, by_c);

        // Smooth spline perimeter from physics ring
        float sx[MAX_BODY_VERTS * BLOB_SUB];
        float sy[MAX_BODY_VERTS * BLOB_SUB];
        int   n = bd->n;
        int   m = n * BLOB_SUB;
        for (int i = 0; i < n; i++) {
            int   i0 = (i - 1 + n) % n, i2 = (i + 1) % n, i3 = (i + 2) % n;
            float x0 = bd->ox[i0] + (bd->px[i0] - bd->ox[i0]) * alpha;
            float y0 = bd->oy[i0] + (bd->py[i0] - bd->oy[i0]) * alpha;
            float x1 = bd->ox[i] + (bd->px[i] - bd->ox[i]) * alpha;
            float y1 = bd->oy[i] + (bd->py[i] - bd->oy[i]) * alpha;
            float x2 = bd->ox[i2] + (bd->px[i2] - bd->ox[i2]) * alpha;
            float y2 = bd->oy[i2] + (bd->py[i2] - bd->oy[i2]) * alpha;
            float x3 = bd->ox[i3] + (bd->px[i3] - bd->ox[i3]) * alpha;
            float y3 = bd->oy[i3] + (bd->py[i3] - bd->oy[i3]) * alpha;
            for (int j = 0; j < BLOB_SUB; j++) {
                float t  = (float)j / (float)BLOB_SUB;
                float t2 = t * t, t3 = t2 * t;
                float a   = -0.5f * t3 + t2 - 0.5f * t;
                float c   = 1.5f * t3 - 2.5f * t2 + 1.0f;
                float d   = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
                float e   = 0.5f * t3 - 0.5f * t2;
                int   idx = i * BLOB_SUB + j;
                sx[idx]   = a * x0 + c * x1 + d * x2 + e * x3;
                sy[idx]   = a * y0 + c * y1 + d * y2 + e * y3;
            }
        }

        // Speed-dependent lean/shear + landing flattening + springy squash/stretch
        float spd_stretch = MU_CLAMP(fabsf(bd->vx_avg) * 0.00018f - fabsf(bd->vy_avg) * 0.00014f, -0.14f, 0.14f);
        if (bd->move_state == MOVE_DIVING)
            spd_stretch = -0.22f;
        float sq_total    = MU_CLAMP(bd->sq + bd->squash * 0.45f + spd_stretch, -0.48f, 0.58f);
        float stretch_x   = 1.0f + sq_total * 0.44f;
        float stretch_y   = 1.0f - sq_total * 0.35f;
        float lean_shear  = MU_CLAMP(bd->vx_avg * 0.00042f, -0.22f, 0.22f) * (0.45f + 0.55f * bd->gnd);
        float ground_flat = bd->gnd * 0.12f * fmaxf(0.0f, -bd->cny);
        for (int k = 0; k < m; k++) {
            float dx = sx[k] - bx_c;
            float dy = sy[k] - by_c;
            float nx = dx * stretch_x - dy * lean_shear;
            float ny = dy * stretch_y;
            if (ny > 0.0f && ground_flat > 0.01f) {
                /* Grounded weight: gently settle bottom contour wider and slightly flatter */
                float belly = fminf(1.0f, ny / fmaxf(bd->R, 12.0f));
                nx *= (1.0f + ground_flat * belly * 0.75f);
                ny *= (1.0f - ground_flat * belly * 0.35f);
            }
            sx[k] = bx_c + nx;
            sy[k] = by_c + ny;
        }

        // Choose colour palette based on sleep / wet / form
        float top[3], bot[3];
        if (asleep) {
            mu_hex_to_lin("#EAE4FA", top);
            mu_hex_to_lin("#9F8FD4", bot);
        } else {
            uint32_t pal_i = bd->id % 3u;
            mu_hex_to_lin(AWAKE_TOP[pal_i], top);
            mu_hex_to_lin(AWAKE_BOT[pal_i], bot);
        }
        if (bd->wet > 0.05f) {
            float wt[3], wb[3];
            mu_hex_to_lin("#FFA8C4", wt);
            mu_hex_to_lin("#E2548E", wb);
            for (int c = 0; c < 3; c++) {
                top[c] += (wt[c] - top[c]) * bd->wet;
                bot[c] += (wb[c] - bot[c]) * bd->wet;
            }
        }
        float ember_glow = 0.0f;
        if (ph->form != FORM_NONE && ph->morph > 0.01f) {
            float ft[3], fb[3];
            if (ph->form == FORM_PUFF) {
                mu_hex_to_lin("#FAF8FF", ft);
                mu_hex_to_lin("#9ED4F0", fb);
            } else if (ph->form == FORM_STONE) {
                mu_hex_to_lin("#CFCBE0", ft);
                mu_hex_to_lin("#7E75A8", fb);
            } else {
                mu_hex_to_lin("#FFE074", ft);
                mu_hex_to_lin("#F0643C", fb);
                ember_glow = ph->morph;
            }
            for (int c = 0; c < 3; c++) {
                top[c] += (ft[c] - top[c]) * ph->morph;
                bot[c] += (fb[c] - bot[c]) * ph->morph;
            }
        }

        float invR = 1.0f / fmaxf(bd->R, 10.0f);
        float seed = (float)(bd->id % 19u) * 0.17f;

        // 1. Emit fill triangle fan (m triangles = m * 3 vertices)
        if (vc + (uint32_t)m * 3u <= max_verts) {
            for (int k = 0; k < m; k++) {
                int kn          = (k + 1) % m;
                out_verts[vc++] = (BlobVert){{bx_c, by_c, 0.5f, 0.5f},
                                             {0.0f, 0.0f, 0.0f, seed},
                                             {top[0], top[1], top[2], 0.0f},
                                             {bot[0], bot[1], bot[2], ember_glow}};
                float g1x = (sx[k] - bx_c) * invR, g1y = (sy[k] - by_c) * invR;
                out_verts[vc++] = (BlobVert){{sx[k], sy[k], 0.5f + g1x * 0.5f, 0.5f + g1y * 0.5f},
                                             {g1x, g1y, 1.0f, seed},
                                             {top[0], top[1], top[2], 0.0f},
                                             {bot[0], bot[1], bot[2], ember_glow}};
                float g2x = (sx[kn] - bx_c) * invR, g2y = (sy[kn] - by_c) * invR;
                out_verts[vc++] = (BlobVert){{sx[kn], sy[kn], 0.5f + g2x * 0.5f, 0.5f + g2y * 0.5f},
                                             {g2x, g2y, 1.0f, seed},
                                             {top[0], top[1], top[2], 0.0f},
                                             {bot[0], bot[1], bot[2], ember_glow}};
            }
        }

        // 2. Emit plum-ink contour ribbon (m quads = m * 6 vertices)
        float half_w = 2.1f + 0.55f * sqrtf((float)bd->count);
        if (vc + (uint32_t)m * 6u <= max_verts) {
            for (int k = 0; k < m; k++) {
                int   kp  = (k - 1 + m) % m;
                int   kn  = (k + 1) % m;
                int   knn = (k + 2) % m;
                float t1x = sx[kn] - sx[kp], t1y = sy[kn] - sy[kp];
                float l1 = fmaxf(hypotf(t1x, t1y), 1e-4f);
                t1x /= l1;
                t1y /= l1;
                float n1x = -t1y, n1y = t1x;

                float t2x = sx[knn] - sx[k], t2y = sy[knn] - sy[k];
                float l2 = fmaxf(hypotf(t2x, t2y), 1e-4f);
                t2x /= l2;
                t2y /= l2;
                float n2x = -t2y, n2y = t2x;

                BlobVert a0     = {{sx[k] + n1x * half_w, sy[k] + n1y * half_w, 0, 0},
                                   {0, 0, 1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert a1     = {{sx[k] - n1x * half_w, sy[k] - n1y * half_w, 0, 0},
                                   {0, 0, -1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert b0     = {{sx[kn] + n2x * half_w, sy[kn] + n2y * half_w, 0, 0},
                                   {0, 0, 1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert b1     = {{sx[kn] - n2x * half_w, sy[kn] - n2y * half_w, 0, 0},
                                   {0, 0, -1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                out_verts[vc++] = a0;
                out_verts[vc++] = a1;
                out_verts[vc++] = b0;
                out_verts[vc++] = a1;
                out_verts[vc++] = b1;
                out_verts[vc++] = b0;
            }
        }

        // 3. Critically-damped Dewdrop Lantern Stalk always gracefully upright on the crown
        float crown_ang = -PI_F * 0.5f + MU_CLAMP(bd->vx_avg * 0.00050f + ph->tilt * 0.40f, -0.50f, 0.50f);
        float root_x    = bx_c + cosf(crown_ang) * bd->R * 0.78f;
        float root_y    = by_c + sinf(crown_ang) * bd->R * 0.78f * stretch_y;
        float stalk_len = 16.0f + 5.5f * sqrtf((float)bd->count);
        float want_tx   = root_x + cosf(crown_ang - 0.22f) * stalk_len - bd->vx_avg * 0.022f;
        float want_ty   = root_y + sinf(crown_ang - 0.22f) * stalk_len;
        float s_dt      = fminf(dt, 0.033f);
        float omega     = 13.5f;
        float fx_st     = (want_tx - vs->tx) * (omega * omega) - vs->tvx * (2.0f * 0.85f * omega);
        float fy_st     = (want_ty - vs->ty) * (omega * omega) - vs->tvy * (2.0f * 0.85f * omega);
        vs->tvx += fx_st * s_dt;
        vs->tvy += fy_st * s_dt;
        vs->tx += vs->tvx * s_dt;
        vs->ty += vs->tvy * s_dt;

        // Keep stalk length bounded
        float sdx = vs->tx - root_x, sdy = vs->ty - root_y;
        float sd = hypotf(sdx, sdy);
        if (sd > stalk_len * 1.35f) {
            vs->tx = root_x + sdx / sd * stalk_len * 1.35f;
            vs->ty = root_y + sdy / sd * stalk_len * 1.35f;
        }

        // Draw 3-segment curved stalk as ink ribbon
        float st_pts[4][2];
        float mid_x = (root_x + vs->tx) * 0.5f + cosf(crown_ang - 0.6f) * 5.0f;
        float mid_y = (root_y + vs->ty) * 0.5f + sinf(crown_ang - 0.6f) * 5.0f;
        for (int s = 0; s < 4; s++) {
            float u = (float)s / 3.0f, iu = 1.0f - u;
            st_pts[s][0] = iu * iu * root_x + 2.0f * iu * u * mid_x + u * u * vs->tx;
            st_pts[s][1] = iu * iu * root_y + 2.0f * iu * u * mid_y + u * u * vs->ty;
        }
        if (vc + 18u <= max_verts) {
            for (int s = 0; s < 3; s++) {
                float    dx = st_pts[s + 1][0] - st_pts[s][0], dy = st_pts[s + 1][1] - st_pts[s][1];
                float    l  = fmaxf(hypotf(dx, dy), 1e-4f);
                float    nx = -dy / l * 1.65f, ny = dx / l * 1.65f;
                BlobVert a0     = {{st_pts[s][0] + nx, st_pts[s][1] + ny, 0, 0},
                                   {0, 0, 1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert a1     = {{st_pts[s][0] - nx, st_pts[s][1] - ny, 0, 0},
                                   {0, 0, -1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert b0     = {{st_pts[s + 1][0] + nx, st_pts[s + 1][1] + ny, 0, 0},
                                   {0, 0, 1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                BlobVert b1     = {{st_pts[s + 1][0] - nx, st_pts[s + 1][1] - ny, 0, 0},
                                   {0, 0, -1.0f, seed},
                                   {ink_col[0], ink_col[1], ink_col[2], 1.0f},
                                   {0, 0, 0, 0}};
                out_verts[vc++] = a0;
                out_verts[vc++] = a1;
                out_verts[vc++] = b0;
                out_verts[vc++] = a1;
                out_verts[vc++] = b1;
                out_verts[vc++] = b0;
            }
        }

        // Glowing Dewdrop Lantern Bud at stalk tip
        float lr = 1.0f, lg = 0.88f, lb = 0.50f;
        if (ph->form == FORM_PUFF) {
            lr = 0.65f;
            lg = 0.92f;
            lb = 1.0f;
        } else if (ph->form == FORM_STONE) {
            lr = 0.78f;
            lg = 0.72f;
            lb = 0.98f;
        } else if (ph->form == FORM_EMBER) {
            lr = 1.0f;
            lg = 0.58f;
            lb = 0.25f;
        }
        float bud_sz  = (12.0f + 2.5f * sqrtf((float)bd->count)) * (asleep ? 0.65f : 1.0f);
        float glow_sz = bud_sz * (asleep ? 1.8f : 3.2f) * (1.0f + 0.08f * sinf(time * 4.2f));
        emit_sprite_face(out_faces, &fc, max_faces, sp_glow, vs->tx, vs->ty, glow_sz, glow_sz, 0.0f, lr, lg, lb,
                         asleep ? 0.35f : 0.72f);
        emit_sprite_face(out_faces, &fc, max_faces, sp_petal, vs->tx, vs->ty, bud_sz, bud_sz,
                         atan2f(sdy, sdx) + PI_F * 0.5f, lr * 1.15f, lg * 1.15f, lb * 1.15f, 0.98f);
        (void)form_k;

        // 4. Expressive Face (eyes, cheeks, mouth) with frame-rate-independent smoothing
        float eye_k = 1.0f - expf(-13.0f * dt);
        vs->look += (MU_CLAMP(bd->vx_avg * 0.014f, -5.5f, 5.5f) - vs->look) * eye_k;
        vs->looky += (MU_CLAMP(bd->vy_avg * 0.011f, -4.0f, 4.0f) - vs->looky) * eye_k;
        vs->blink -= dt;
        bool blinking = false;
        if (vs->blink < 0.0f) {
            if (vs->blink > -0.11f)
                blinking = true;
            else
                vs->blink = 2.4f + (float)((bd->id * 7u) % 11u) * 0.32f;
        }

        float f_sc     = bd->R / 24.0f;
        float face_rot = MU_CLAMP(bd->vx_avg * 0.00065f + ph->tilt * 0.32f, -0.34f, 0.34f);
        float fx_c     = bx_c + vs->look * f_sc;
        float fy_c     = by_c + (-2.0f + vs->looky) * f_sc;
        float eye_sep  = 12.2f * f_sc;
        float eye_sz   = 9.2f * f_sc;

        bool bracing  = (bd->hurt_cd > 0.15f || bd->move_state == MOVE_DIVING || sq_total > 0.34f);
        bool thrilled = (bd->move_state == MOVE_BOUNCING || bd->move_state == MOVE_GLIDING || bd->jump_hold_t > 0.06f ||
                         bd->in_wind > 0.35f);
        const AtlasSprite *eye_sp =
            asleep || blinking ? sp_eye_sleep : (bracing ? sp_eye_brace : (thrilled ? sp_eye_happy : sp_eye_open));
        emit_sprite_face(out_faces, &fc, max_faces, eye_sp, fx_c - eye_sep * cosf(face_rot),
                         fy_c - eye_sep * sinf(face_rot), eye_sz, eye_sz, face_rot, 1, 1, 1, 1);
        emit_sprite_face(out_faces, &fc, max_faces, eye_sp, fx_c + eye_sep * cosf(face_rot),
                         fy_c + eye_sep * sinf(face_rot), eye_sz, eye_sz, face_rot, 1, 1, 1, 1);

        if (!asleep) {
            float ch_sep = 15.5f * f_sc;
            float ch_y   = fy_c + 4.5f * f_sc;
            emit_sprite_face(out_faces, &fc, max_faces, sp_cheek, fx_c - ch_sep * cosf(face_rot),
                             ch_y - ch_sep * sinf(face_rot), 8.0f * f_sc, 5.5f * f_sc, face_rot, 1, 1, 1, 0.72f);
            emit_sprite_face(out_faces, &fc, max_faces, sp_cheek, fx_c + ch_sep * cosf(face_rot),
                             ch_y + ch_sep * sinf(face_rot), 8.0f * f_sc, 5.5f * f_sc, face_rot, 1, 1, 1, 0.72f);
            bool open_m             = (bd->move_state == MOVE_BOUNCING || bd->move_state == MOVE_DIVING ||
                                       bd->move_state == MOVE_UNDERWATER || (bd->air > 0.08f && bd->vy_avg < -130.0f));
            const AtlasSprite *m_sp = open_m ? sp_mouth_o : sp_mouth_sm;
            emit_sprite_face(out_faces, &fc, max_faces, m_sp, fx_c - 3.5f * f_sc * sinf(face_rot),
                             fy_c + 5.0f * f_sc * cosf(face_rot), 8.0f * f_sc, 6.2f * f_sc, face_rot, 1, 1, 1, 0.95f);
        }
    }

    // Compact dead vis states
    for (uint32_t i = 0; i < b->count;) {
        if (b->states[i].seen_frame != b->frame)
            b->states[i] = b->states[--b->count];
        else
            i++;
    }

    *out_vert_count = vc;
    *out_face_count = fc;
}

/* ============================================================
 * 7. ENTITIES, INTERACTIVE MECHANICS, PARTICLES & CAMSPRING
 * ============================================================ */

void particles_spawn(ParticlePool *pp, float x, float y, float vx, float vy, float sz, float ttl, float r, float g,
                     float b, float a, uint8_t kind) {
    if (pp->count >= MAX_PARTS)
        return;
    uint32_t i  = pp->count++;
    pp->x[i]    = x;
    pp->y[i]    = y;
    pp->vx[i]   = vx;
    pp->vy[i]   = vy;
    pp->sz[i]   = sz;
    pp->life[i] = ttl;
    pp->ttl[i]  = ttl;
    pp->r[i]    = r;
    pp->g[i]    = g;
    pp->b[i]    = b;
    pp->a[i]    = a;
    pp->kind[i] = kind;
    pp->ang[i]  = (float)(mu_pcg32_next_u32(&pp->rng) % 628u) * 0.01f;
    pp->spin[i] = ((float)(mu_pcg32_next_u32(&pp->rng) % 200u) - 100.0f) * 0.04f;
}

void particles_step_and_draw(ParticlePool *pp, const Assets *as, float dt, float gx, float gy, SpriteRec *out,
                             uint32_t *cnt, uint32_t max_cnt) {
    const AtlasSprite *sp_glow  = assets_find(as, "soft_glow");
    const AtlasSprite *sp_petal = assets_find(as, "spark_petal");
    const AtlasSprite *sp_ring  = assets_find(as, "ring_halo");
    const AtlasSprite *sp_star  = assets_find(as, "spark_star");

    for (uint32_t i = 0; i < pp->count;) {
        pp->life[i] -= dt;
        if (pp->life[i] <= 0.0f) {
            uint32_t last = --pp->count;
            if (i != last) {
                pp->x[i]    = pp->x[last];
                pp->y[i]    = pp->y[last];
                pp->vx[i]   = pp->vx[last];
                pp->vy[i]   = pp->vy[last];
                pp->sz[i]   = pp->sz[last];
                pp->life[i] = pp->life[last];
                pp->ttl[i]  = pp->ttl[last];
                pp->r[i]    = pp->r[last];
                pp->g[i]    = pp->g[last];
                pp->b[i]    = pp->b[last];
                pp->a[i]    = pp->a[last];
                pp->kind[i] = pp->kind[last];
                pp->ang[i]  = pp->ang[last];
                pp->spin[i] = pp->spin[last];
            }
            continue;
        }
        uint8_t k    = pp->kind[i];
        float   grav = (k == 2) ? 0.08f : ((k == 1 || k == 4) ? 0.22f : ((k == 3) ? 0.0f : -0.05f));
        pp->vx[i]    = (pp->vx[i] + gx * grav * dt) * expf(-1.2f * dt);
        pp->vy[i]    = (pp->vy[i] + gy * grav * dt) * expf(-1.2f * dt);
        pp->x[i] += pp->vx[i] * dt;
        pp->y[i] += pp->vy[i] * dt;
        pp->ang[i] += pp->spin[i] * dt;

        if (*cnt < max_cnt) {
            float              t01  = 1.0f - pp->life[i] / pp->ttl[i];
            float              fade = (1.0f - t01 * t01);
            const AtlasSprite *sp   = (k == 1) ? sp_petal : ((k == 3) ? sp_ring : ((k == 4) ? sp_star : sp_glow));
            float              sz =
                (k == 3) ? (pp->sz[i] * (0.45f + 1.55f * t01)) : (pp->sz[i] * (k == 0 ? (1.0f - 0.35f * t01) : 1.0f));
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = {pp->x[i], pp->y[i], sz, sz},
                .anchor_rot = {sp->ax, sp->ay, pp->ang[i], 0.0f},
                .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
                .color      = {pp->r[i], pp->g[i], pp->b[i], pp->a[i] * fade},
                .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
            };
        }
        i++;
    }
}

static void emit_sp(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp, float x, float y, float sc,
                    float rot, float skew, float r, float g, float b, float a, float wake, float flash, float seed) {
    if (*cnt >= max_cnt || !sp)
        return;
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = {x, y, sp->w * sc, sp->h * sc},
        .anchor_rot = {sp->ax, sp->ay, rot, skew},
        .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
        .color      = {r, g, b, a},
        .fx         = {wake, flash, seed, 0.0f},
    };
}

void cam_spring_init(CamSpring *c, float x, float y, float zoom) {
    memset(c, 0, sizeof *c);
    c->x           = x;
    c->y           = y;
    c->zoom        = zoom > 0.1f ? zoom : 1.0f;
    c->initialized = true;
}

void cam_spring_rebase(CamSpring *c, float dx) { c->x -= dx; }

void cam_spring_step(CamSpring *c, const Physics *ph, const World *w, float dt, float alpha) {
    const Body *lead = NULL;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        const Body *b = &ph->bodies[i];
        if (!b->dead && !b->bubble && (!lead || b->count > lead->count))
            lead = b;
    }
    if (!lead)
        return;

    float lx = lead->pcx + (lead->cx - lead->pcx) * alpha;
    float ly = lead->pcy + (lead->cy - lead->pcy) * alpha;
    if (!c->initialized) {
        cam_spring_init(c, lx + 110.0f, ly - 55.0f, 1.0f);
    }

    float sub   = fminf(dt, 0.033f);
    float steer = MU_CLAMP(ph->tilt / 0.46f, -1.0f, 1.0f);

    /* Velocity look-ahead + vertical tracking + landing anticipation */
    float want_lx = 95.0f + MU_CLAMP(lead->vx_avg * 0.28f + steer * 42.0f, -135.0f, 195.0f);
    float want_ly = -48.0f + MU_CLAMP(lead->vy_avg * 0.085f, -55.0f, 85.0f);

    float want_land_ant = 0.0f;
    if (lead->contacts == 0 && lead->vy_avg > 140.0f && w) {
        float pred_x = lx + MU_CLAMP(lead->vx_avg * 0.34f, -140.0f, 220.0f);
        float gy     = world_height_at(w, pred_x);
        float drop   = gy - ly;
        if (drop > 20.0f && drop < 320.0f) {
            want_land_ant = MU_CLAMP((drop - 60.0f) * 0.24f, 0.0f, 52.0f);
        }
    }

    float lk = 1.0f - expf(-7.5f * sub);
    c->look_x += (want_lx - c->look_x) * lk;
    c->look_y += (want_ly - c->look_y) * lk;
    c->land_ant_y += (want_land_ant - c->land_ant_y) * (1.0f - expf(-8.5f * sub));

    float tx = lx + c->look_x;
    float ty = MU_CLAMP(ly + c->look_y + c->land_ant_y, 240.0f, WORLD_H - 180.0f);

    /* Critically damped spring (zeta = 1.0): responsive, zero overshoot, zero jitter */
    float omx = 10.6f, omy = 8.8f;
    float ax = (tx - c->x) * (omx * omx) - 2.0f * omx * c->vx;
    float ay = (ty - c->y) * (omy * omy) - 2.0f * omy * c->vy;
    c->vx += ax * sub;
    c->vy += ay * sub;
    c->x += c->vx * sub;
    c->y += c->vy * sub;

    /* Adaptive zoom based on speed & altitude above floor */
    float spd       = hypotf(lead->vx_avg, lead->vy_avg * 0.55f);
    float speed_out = MU_CLAMP((spd - 260.0f) / 480.0f, 0.0f, 1.0f) * 0.14f;
    float form_z    = (ph->form == FORM_PUFF) ? -0.05f : 0.0f;
    float want_z    = MU_CLAMP(1.02f - speed_out + form_z, 0.84f, 1.04f);
    float omz       = 3.6f;
    float az        = (want_z - c->zoom) * (omz * omz) - 2.0f * omz * c->zv;
    c->zv += az * sub;
    c->zoom = MU_CLAMP(c->zoom + c->zv * sub, 0.80f, 1.08f);

    /* Subtle horizon roll matching steering without disorientation */
    float want_tilt = MU_CLAMP(ph->tilt * 0.07f + lead->vx_avg * 0.00003f, -0.045f, 0.045f);
    c->tilt += (want_tilt - c->tilt) * (1.0f - expf(-8.0f * sub));
}

void entities_step_fixed(Entities *e, Physics *ph, float dt, float time) {
    /* Bouncecaps & Jellies spring simulation */
    for (uint32_t i = 0; i < e->cap_count; i++) {
        Collider *col = &ph->colliders[e->caps[i].col_idx];
        if (e->caps[i].jelly) {
            e->caps[i].y = e->caps[i].y0 + sinf(time * 1.8f + e->caps[i].ph) * e->caps[i].bob;
            col->y       = e->caps[i].y;
        }
        e->caps[i].sq_v += (-260.0f * e->caps[i].sq - 14.0f * e->caps[i].sq_v) * dt;
        e->caps[i].sq = MU_CLAMP(e->caps[i].sq + e->caps[i].sq_v * dt, -0.35f, 0.55f);
    }

    /* Buoyant Floating Lily Pads: dip under weight and ride current level */
    for (uint32_t i = 0; i < e->lily_count; i++) {
        if (!e->lilies[i].active)
            continue;
        Collider *col    = &ph->colliders[e->lilies[i].col_idx];
        float     base_y = e->lilies[i].y0;
        if (e->lilies[i].pool_idx < ph->water_count) {
            base_y = ph->waters[e->lilies[i].pool_idx].y + 8.0f;
        }
        base_y += sinf(time * 2.1f + e->lilies[i].ph) * 4.0f;
        float weight = 0.0f;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            const Body *b = &ph->bodies[bi];
            if (!b->dead && fabsf(b->cx - e->lilies[i].x) < e->lilies[i].r + b->R * 0.85f &&
                b->cy < e->lilies[i].y + 10.0f && (e->lilies[i].y - b->cy) < b->R + 36.0f) {
                weight += (float)b->count * (ph->form == FORM_STONE ? 3.2f : 1.0f);
            }
        }
        float sink_target = base_y + fminf(46.0f, weight * 7.5f);
        float acc         = (sink_target - e->lilies[i].y) * 62.0f - e->lilies[i].vy * 8.5f;
        e->lilies[i].vy += acc * dt;
        e->lilies[i].y += e->lilies[i].vy * dt;
        e->lilies[i].tilt += ((weight > 0.1f ? 0.05f : 0.0f) - e->lilies[i].tilt) * fminf(1.0f, dt * 6.0f);
        col->y        = e->lilies[i].y + 12.0f;
        col->carry_vy = e->lilies[i].vy;
        col->carry_vx = 0.0f;
    }

    /* Moving Ferries / Platforms with clean velocity transfer */
    for (uint32_t i = 0; i < e->plat_count; i++) {
        Collider *col = &ph->colliders[e->plats[i].col_idx];
        if (!e->plats[i].active) {
            col->carry_vx = col->carry_vy = 0.0f;
            continue;
        }
        float ang      = time * e->plats[i].freq + e->plats[i].ph;
        float u        = 0.5f - 0.5f * cosf(ang);
        float du       = 0.5f * e->plats[i].freq * sinf(ang);
        float nx       = e->plats[i].x0 + e->plats[i].dx * u;
        float ny       = e->plats[i].y0 + e->plats[i].dy * u;
        e->plats[i].vx = e->plats[i].dx * du;
        e->plats[i].vy = e->plats[i].dy * du;
        e->plats[i].x  = nx;
        e->plats[i].y  = ny;
        col->x         = nx;
        col->y         = ny + 14.0f;
        col->carry_vx  = e->plats[i].vx;
        col->carry_vy  = e->plats[i].vy;
    }
}

void entities_step(Entities *e, World *w, Physics *ph, ParticlePool *pp, float dt, float time, FormKind *cur_form,
                   float *form_t, float *out_shake, float *out_dawn_boost) {
    e->ev_seed = e->ev_glim = e->ev_secret = e->ev_hurt = e->ev_shrine = e->ev_shield = e->ev_switch = false;
    if (e->toast_t > 0.0f)
        e->toast_t = fmaxf(0.0f, e->toast_t - dt);
    if (e->combo < 1)
        e->combo = 1;
    if (e->combo_t > 0.0f) {
        e->combo_t -= dt;
        if (e->combo_t <= 0.0f) {
            e->combo   = 1;
            e->combo_t = 0.0f;
        }
    }

    // 1. Sunseeds (grow Dawnling swarm up to 12 & recharge Lantern Shield!)
    for (uint32_t i = 0; i < e->seed_count; i++) {
        if (e->seeds[i].taken)
            continue;
        float sx = e->seeds[i].x, sy = e->seeds[i].y;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead || b->bubble)
                continue;
            if (hypotf(b->cx - sx, b->cy - sy) < b->R + 36.0f) {
                e->seeds[i].taken = true;
                e->got_seeds++;
                e->ev_seed   = true;
                e->shield    = 1;
                b->air_jumps = 1;
                e->combo     = MU_MIN(8, e->combo + 1);
                e->combo_t   = 3.4f;
                e->score += 100 * e->combo;
                *out_dawn_boost = fminf(0.45f, *out_dawn_boost + 0.04f);
                world_stamp_wake(w, sx, sy, 260.0f, 130.0f);
                if (physics_total(ph) < 12) {
                    physics_add(ph, 1, sx, sy - 16.0f, b->vx_avg * 0.4f, -220.0f, 0.7f);
                }
                particles_spawn(pp, sx, sy, 0, 0, 120.0f, 0.55f, 1.0f, 0.90f, 0.45f, 0.85f, 3);
                for (int p = 0; p < 14; p++) {
                    float a = ((float)p / 14.0f) * TAU_F;
                    particles_spawn(pp, sx, sy, cosf(a) * 165.0f, sinf(a) * 165.0f - 40.0f, 16.0f, 0.75f, 1.0f, 0.85f,
                                    0.35f, 0.95f, 1);
                }
                break;
            }
        }
    }

    // 2. Glimmers (normal, sun, prism — magnetic pull, Flow Combo & instant flutter refresh!)
    for (uint32_t i = 0; i < e->glim_count; i++) {
        if (e->glims[i].taken)
            continue;
        float gx = e->glims[i].x, gy = e->glims[i].y;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead || b->bubble)
                continue;
            float d = hypotf(b->cx - gx, b->cy - gy);
            if (d < b->R + 82.0f && d > b->R + 40.0f) {
                e->glims[i].x += (b->cx - gx) * fminf(1.0f, dt * 7.5f);
                e->glims[i].y += (b->cy - gy) * fminf(1.0f, dt * 7.5f);
                gx = e->glims[i].x;
                gy = e->glims[i].y;
            }
            if (d < b->R + 46.0f) {
                uint8_t gk        = e->glims[i].kind;
                e->glims[i].taken = true;
                e->got_glims++;
                e->ev_glim   = true;
                b->air_jumps = 1; /* Mid-air glimmer refreshes Dewdrop Flutter! */
                e->combo     = MU_MIN(8, e->combo + (gk == 2u ? 2 : 1));
                e->combo_t   = 2.8f;
                int val      = (gk == 2u) ? 100 : ((gk == 1u) ? 35 : 15);
                e->score += val * e->combo;
                if (e->shield == 0) {
                    e->shield_prog += (gk == 2u) ? 3 : 1;
                    if (e->shield_prog >= 5) {
                        e->shield      = 1;
                        e->shield_prog = 0;
                        e->ev_shield   = true;
                        particles_spawn(pp, b->cx, b->cy, 0, 0, 110.0f, 0.5f, 0.5f, 0.95f, 1.0f, 0.85f, 3);
                    }
                }
                world_stamp_wake(w, gx, gy, 130.0f + (float)e->combo * 14.0f, 75.0f);
                if (gk == 2u) {
                    particles_spawn(pp, gx, gy, 0, 0, 100.0f, 0.45f, 1.0f, 0.72f, 0.98f, 0.85f, 3);
                }
                for (int p = 0; p < (gk == 2u ? 10 : 6); p++) {
                    float a = ((float)p / (gk == 2u ? 10.0f : 6.0f)) * TAU_F;
                    particles_spawn(pp, gx, gy, cosf(a) * 120.0f, sinf(a) * 120.0f, 14.0f, 0.45f, gk ? 1.0f : 0.45f,
                                    gk ? 0.85f : 0.95f, gk == 2u ? 0.98f : 0.92f, 0.9f, gk == 2u ? 4u : 0u);
                }
                break;
            }
        }
    }

    // 3. Bouncecaps & Jellies hit feedback (spring step runs in entities_step_fixed)
    for (uint32_t i = 0; i < e->cap_count; i++) {
        Collider *col = &ph->colliders[e->caps[i].col_idx];
        if (col->hit) {
            e->caps[i].sq   = 0.48f;
            e->caps[i].sq_v = 4.5f;
            e->score += 25 * e->combo;
            e->combo_t = fmaxf(e->combo_t, 2.4f);
            particles_spawn(pp, e->caps[i].x, e->caps[i].y - 16.0f, 0, 0, 115.0f, 0.42f, e->caps[i].gold ? 1.0f : 0.75f,
                            0.92f, 0.85f, 0.7f, 3);
        }
    }

    // 4. Prickles (Stone form crushes & scores bonus!)
    for (uint32_t i = 0; i < e->prickle_count; i++) {
        if (e->prickles[i].hit > 0.0f)
            e->prickles[i].hit = fmaxf(0.0f, e->prickles[i].hit - dt * 3.0f);
        float px = e->prickles[i].x, py = e->prickles[i].y, pr = e->prickles[i].r;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead)
                continue;
            float dx = b->cx - px, dy = b->cy - py;
            float d = hypotf(dx, dy);
            if (d < b->R + pr * 0.78f) {
                if (*cur_form == FORM_STONE && b->hurt_cd <= 0.0f) {
                    b->hurt_cd = 0.35f;
                    e->score += 75 * e->combo;
                    e->combo           = MU_MIN(8, e->combo + 1);
                    e->combo_t         = 2.8f;
                    e->prickles[i].hit = 1.0f;
                    particles_spawn(pp, px, py, 0, 0, 95.0f, 0.4f, 0.85f, 0.80f, 1.0f, 0.8f, 3);
                    continue;
                }
                if (b->hurt_cd > 0.0f)
                    continue;
                float nx = dx / fmaxf(d, 1.0f), ny = dy / fmaxf(d, 1.0f);
                for (int k = 0; k < b->n; k++) {
                    b->vx[k] = nx * 410.0f;
                    b->vy[k] = ny * 350.0f - 230.0f;
                }
                b->hurt_cd         = 1.40f;
                e->prickles[i].hit = 1.0f;
                e->ev_hurt         = true;
                e->combo           = 1;
                e->combo_t         = 0.0f;
                *out_shake         = fmaxf(*out_shake, 0.42f);
                if (b->count > 1) {
                    b->count--;
                    b->R       = 24.0f * sqrtf((float)b->count);
                    Body *lost = physics_add(ph, 1, b->cx - nx * 24.0f, b->cy - 20.0f, -nx * 260.0f, -260.0f, 0.85f);
                    if (lost)
                        lost->no_merge = 0.7f;
                } else if (physics_total(ph) <= 1) {
                    if (e->shield > 0) {
                        e->shield      = 0;
                        e->shield_prog = 0;
                        particles_spawn(pp, b->cx, b->cy, 0, 0, 140.0f, 0.5f, 0.65f, 0.92f, 1.0f, 0.9f, 3);
                    } else {
                        e->game_over = true;
                    }
                }
                for (int p = 0; p < 10; p++) {
                    float a = ((float)p / 10.0f) * TAU_F;
                    particles_spawn(pp, b->cx, b->cy, cosf(a) * 180.0f, sinf(a) * 180.0f, 14.0f, 0.45f, 1.0f, 0.55f,
                                    0.65f, 0.9f, 0);
                }
            }
        }
    }

    // 5. Tide Shells
    for (uint32_t i = 0; i < e->shell_count; i++) {
        WaterPool *wp = &ph->waters[e->shells[i].pool_idx];
        if (!e->shells[i].open) {
            for (uint32_t bi = 0; bi < ph->body_count; bi++) {
                Body *b = &ph->bodies[bi];
                if (!b->dead && hypotf(b->cx - e->shells[i].x, b->cy - e->shells[i].y) < b->R + 40.0f) {
                    e->shells[i].open = true;
                    wp->target        = e->shells[i].to;
                    world_stamp_wake(w, e->shells[i].x, e->shells[i].y, 260.0f, 120.0f);
                    e->score += 120 * e->combo;
                    break;
                }
            }
        } else {
            e->shells[i].t = fminf(1.0f, e->shells[i].t + dt * 2.5f);
            wp->y += (wp->target - wp->y) * fminf(1.0f, dt * 1.4f);
        }
    }

    // 6. Form Blooms
    for (uint32_t i = 0; i < e->bloom_count; i++) {
        if (e->blooms[i].cd > 0.0f) {
            e->blooms[i].cd = fmaxf(0.0f, e->blooms[i].cd - dt);
            continue;
        }
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && hypotf(b->cx - e->blooms[i].x, b->cy - (e->blooms[i].y - 34.0f)) < b->R + 36.0f) {
                *cur_form       = e->blooms[i].type;
                *form_t         = (*cur_form == FORM_PUFF) ? 8.5f : (*cur_form == FORM_STONE ? 10.0f : 12.0f);
                e->blooms[i].cd = 8.0f;
                b->air_jumps    = 1;
                world_stamp_wake(w, e->blooms[i].x, e->blooms[i].y, 180.0f, 90.0f);
                particles_spawn(pp, e->blooms[i].x, e->blooms[i].y - 30.0f, 0, 0, 110.0f, 0.45f, 1, 0.95f, 0.8f, 0.85f,
                                3);
                break;
            }
        }
    }

    // 7. Sleepy Plugs
    for (uint32_t i = 0; i < e->plug_count; i++) {
        Collider *col  = &ph->colliders[e->plugs[i].col_idx];
        int       load = 0;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && b->cy < e->plugs[i].y && fabsf(b->cx - e->plugs[i].x) < e->plugs[i].r + b->R &&
                (e->plugs[i].y - b->cy) < e->plugs[i].r + b->R + 24.0f) {
                load += (*cur_form == FORM_STONE ? b->count * 3 : b->count);
            }
        }
        e->plugs[i].load = (float)load;
        if (load >= e->plugs[i].need)
            e->plugs[i].latched = true;
        float target_y = e->plugs[i].latched ? e->plugs[i].y_down : e->plugs[i].y_up;
        e->plugs[i].y += (target_y - e->plugs[i].y) * fminf(1.0f, dt * 2.0f);
        col->y = e->plugs[i].y;
        e->plugs[i].eye += ((e->plugs[i].latched ? 1.0f : 0.0f) - e->plugs[i].eye) * fminf(1.0f, dt * 4.0f);
    }

    // 8. Thin Ice Sheets (cracks under Stone weight or instant Dive impact!)
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        if (e->sheets[i].broken)
            continue;
        int weight = 0;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && b->cx >= e->sheets[i].x0 && b->cx <= e->sheets[i].x1 &&
                fabsf(b->cy + b->R - e->sheets[i].y) < 38.0f) {
                int dive_w = (b->move_state == MOVE_DIVING || b->vy_avg > 450.0f) ? 4 : 0;
                weight += (*cur_form == FORM_STONE ? b->count * 4 : b->count) + dive_w;
                if (dive_w > 0)
                    e->sheets[i].crack = fmaxf(e->sheets[i].crack, 0.85f);
            }
        }
        if (weight >= e->sheets[i].need) {
            e->sheets[i].crack += dt * 3.0f;
            if (e->sheets[i].crack >= 1.0f) {
                e->sheets[i].broken = true;
                for (uint32_t c = 0; c < e->sheets[i].col_count; c++) {
                    ph->colliders[e->sheets[i].col_start + c].active = false;
                }
                *out_shake = fmaxf(*out_shake, 0.45f);
                e->score += 80 * e->combo;
                for (int p = 0; p < 10; p++) {
                    float px = e->sheets[i].x0 + (e->sheets[i].x1 - e->sheets[i].x0) * ((float)p / 9.0f);
                    particles_spawn(pp, px, e->sheets[i].y, ((float)(p % 3) - 1.0f) * 90.0f, -150.0f, 16.0f, 0.55f,
                                    0.80f, 0.96f, 1.0f, 0.9f, 4);
                }
            }
        }
    }

    // 9. Frozen Sunseeds (shattered by Stone, Ember, or Air Dive)
    for (uint32_t i = 0; i < e->frozen_count; i++) {
        if (e->frozens[i].broken)
            continue;
        if (e->frozens[i].hit > 0.0f)
            e->frozens[i].hit = fmaxf(0.0f, e->frozens[i].hit - dt * 3.0f);
        if (e->frozens[i].cd > 0.0f)
            e->frozens[i].cd = fmaxf(0.0f, e->frozens[i].cd - dt);
        Collider *col  = &ph->colliders[e->frozens[i].col_idx];
        bool      melt = (*cur_form == FORM_EMBER || *cur_form == FORM_STONE);
        if (col->hit && e->frozens[i].cd <= 0.0f) {
            for (uint32_t bi = 0; bi < ph->body_count; bi++) {
                if (!ph->bodies[bi].dead && ph->bodies[bi].move_state == MOVE_DIVING)
                    melt = true;
            }
            e->frozens[i].hp -= melt ? 2.0f : 1.0f;
            e->frozens[i].hit = 1.0f;
            e->frozens[i].cd  = 0.25f;
            *out_shake        = fmaxf(*out_shake, 0.3f);
            if (e->frozens[i].hp <= 0.0f) {
                e->frozens[i].broken = true;
                col->active          = false;
                e->got_seeds++;
                e->score += 150 * e->combo;
                *out_dawn_boost = fminf(0.45f, *out_dawn_boost + 0.05f);
                if (physics_total(ph) < 12) {
                    physics_add(ph, 1, e->frozens[i].x, e->frozens[i].y - 12.0f, 0.0f, -240.0f, 0.7f);
                }
                world_stamp_wake(w, e->frozens[i].x, e->frozens[i].y, 200.0f, 100.0f);
                particles_spawn(pp, e->frozens[i].x, e->frozens[i].y, 0, 0, 120.0f, 0.5f, 0.7f, 0.95f, 1.0f, 0.85f, 3);
            }
        }
    }

    // 10. Falling Icicles (dodge or shatter with Stone form!)
    for (uint32_t i = 0; i < e->icicle_count; i++) {
        if (e->icicles[i].state == 3u)
            continue;
        if (e->icicles[i].state == 0u) {
            for (uint32_t bi = 0; bi < ph->body_count; bi++) {
                Body *b = &ph->bodies[bi];
                if (!b->dead && fabsf(b->cx - e->icicles[i].x) < 95.0f && b->cy > e->icicles[i].y) {
                    e->icicles[i].state = 1u;
                    e->icicles[i].t     = 0.0f;
                    break;
                }
            }
        } else if (e->icicles[i].state == 1u) {
            e->icicles[i].t += dt;
            e->icicles[i].fx = e->icicles[i].x + sinf(time * 52.0f) * 3.0f;
            if (e->icicles[i].t >= 0.35f) {
                e->icicles[i].state = 2u;
                e->icicles[i].fx    = e->icicles[i].x;
                e->icicles[i].vy    = 90.0f;
            }
        } else if (e->icicles[i].state == 2u) {
            e->icicles[i].vy += 1200.0f * dt;
            e->icicles[i].fy += e->icicles[i].vy * dt;
            for (uint32_t bi = 0; bi < ph->body_count; bi++) {
                Body *b = &ph->bodies[bi];
                if (!b->dead && hypotf(b->cx - e->icicles[i].fx,
                                       b->cy - (e->icicles[i].fy + e->icicles[i].len * 0.5f)) < b->R + 22.0f) {
                    e->icicles[i].state = 3u;
                    if (*cur_form != FORM_STONE && b->hurt_cd <= 0.0f) {
                        b->hurt_cd = 1.1f;
                        e->ev_hurt = true;
                        e->combo   = 1;
                        e->combo_t = 0.0f;
                        *out_shake = fmaxf(*out_shake, 0.35f);
                        if (physics_total(ph) <= 1) {
                            if (e->shield > 0) {
                                e->shield      = 0;
                                e->shield_prog = 0;
                            } else
                                e->game_over = true;
                        }
                    } else {
                        e->score += 50 * e->combo;
                    }
                    break;
                }
            }
            if (world_sdf(w, e->icicles[i].fx, e->icicles[i].fy + e->icicles[i].len) < 0.0f) {
                e->icicles[i].state = 3u;
                for (int p = 0; p < 6; p++) {
                    particles_spawn(pp, e->icicles[i].fx, e->icicles[i].fy + e->icicles[i].len,
                                    ((float)(p % 3) - 1.0f) * 90.0f, -120.0f, 12.0f, 0.4f, 0.85f, 0.96f, 1.0f, 0.9f, 4);
                }
            }
        }
    }

    // 11. Secret Moonblossoms (0), Shield Dews (1), & Star Relics (2)
    for (uint32_t i = 0; i < e->secret_count; i++) {
        if (e->secrets[i].found) {
            e->secrets[i].t = fminf(1.0f, e->secrets[i].t + dt * 2.0f);
            continue;
        }
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && hypotf(b->cx - e->secrets[i].x, b->cy - e->secrets[i].y) < b->R + 38.0f) {
                e->secrets[i].found = true;
                uint8_t sk          = e->secrets[i].kind;
                if (sk == 1u) {
                    e->shield      = 1;
                    e->shield_prog = 0;
                    e->ev_shield   = true;
                    e->score += 200 * e->combo;
                    particles_spawn(pp, e->secrets[i].x, e->secrets[i].y, 0, 0, 130.0f, 0.55f, 0.55f, 0.95f, 1.0f, 0.9f,
                                    3);
                } else {
                    e->got_secrets++;
                    e->ev_secret = true;
                    e->combo     = MU_MIN(8, e->combo + 2);
                    e->combo_t   = 3.4f;
                    e->score += (sk == 2u ? 500 : 250) * e->combo;
                    *out_dawn_boost = fminf(0.45f, *out_dawn_boost + 0.08f);
                    particles_spawn(pp, e->secrets[i].x, e->secrets[i].y, 0, 0, 140.0f, 0.6f, 1.0f, 0.88f, 0.65f, 0.9f,
                                    3);
                    for (int p = 0; p < 12; p++) {
                        float a = ((float)p / 12.0f) * TAU_F;
                        particles_spawn(pp, e->secrets[i].x, e->secrets[i].y, cosf(a) * 160.0f, sinf(a) * 160.0f, 16.0f,
                                        0.7f, 1.0f, 0.92f, 0.6f, 0.95f, 4);
                    }
                }
                world_stamp_wake(w, e->secrets[i].x, e->secrets[i].y, 280.0f, 120.0f);
                break;
            }
        }
    }

    // 12. Endless Awakening Shrines (seamless milestone celebration without stopping journey!)
    for (uint32_t i = 0; i < e->check_count; i++) {
        if (e->checks[i].lit) {
            e->checks[i].t = fminf(1.0f, e->checks[i].t + dt * 1.5f);
            continue;
        }
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && fabsf(b->cx - e->checks[i].x) < b->R + 75.0f &&
                fabsf(b->cy - (e->checks[i].y - 55.0f)) < 140.0f) {
                e->checks[i].lit = true;
                e->shrines_lit++;
                e->ev_shrine   = true;
                e->shield      = 1;
                e->shield_prog = 0;
                e->combo       = MU_MIN(8, e->combo + 1);
                e->combo_t     = 3.8f;
                e->score += 400 + (int)e->checks[i].dist_m;
                *out_dawn_boost = fminf(0.45f, *out_dawn_boost + 0.14f);
                BiomeProfile bp;
                biome_profile(e->checks[i].biome, &bp);
                snprintf(e->toast, sizeof e->toast, "Shrine Lit  -  %s (%um)", bp.name, e->checks[i].dist_m);
                e->toast_t = 3.2f;
                world_stamp_wake(w, e->checks[i].x, e->checks[i].y - 60.0f, 650.0f, 180.0f);
                particles_spawn(pp, e->checks[i].x, e->checks[i].y - 80.0f, 0, 0, 220.0f, 0.75f, 1.0f, 0.90f, 0.48f,
                                0.95f, 3);
                for (int p = 0; p < 28; p++) {
                    float a  = ((float)p / 28.0f) * TAU_F;
                    float sp = 140.0f + (float)(p % 5) * 45.0f;
                    particles_spawn(pp, e->checks[i].x, e->checks[i].y - 80.0f, cosf(a) * sp, sinf(a) * sp - 110.0f,
                                    18.0f, 1.15f, 1.0f, 0.88f, 0.45f, 0.95f, (p % 2) ? 1u : 4u);
                }
                break;
            }
        }
    }

    // 13. Abyss Fall Protection (bottom of world rescue via Shield, else Game Over)
    for (uint32_t bi = 0; bi < ph->body_count; bi++) {
        Body *b = &ph->bodies[bi];
        if (!b->dead && b->cy > WORLD_H - 36.0f) {
            if (e->shield > 0) {
                e->shield  = 0;
                e->ev_hurt = true;
                for (int k = 0; k < b->n; k++) {
                    b->py[k] -= 120.0f;
                    b->vy[k] = -780.0f;
                }
                particles_spawn(pp, b->cx, b->cy, 0, 0, 140.0f, 0.5f, 0.6f, 0.95f, 1.0f, 0.9f, 3);
            } else if (physics_total(ph) <= 1) {
                e->game_over = true;
            } else {
                b->dead = true;
            }
        }
    }

    // 14. Crystal Chime Switches & Living Critter Interactions
    for (uint32_t i = 0; i < e->switch_count; i++) {
        if (e->switches[i].hit_t > 0.0f)
            e->switches[i].hit_t = fmaxf(0.0f, e->switches[i].hit_t - dt);
        if (e->switches[i].triggered)
            continue;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && hypotf(b->cx - e->switches[i].x, b->cy - e->switches[i].y) < b->R + 38.0f) {
                e->switches[i].triggered = true;
                e->switches[i].hit_t     = 1.0f;
                e->ev_switch             = true;
                e->combo                 = MU_MIN(8, e->combo + 1);
                e->combo_t               = 3.2f;
                e->score += 180 * e->combo;
                uint32_t tid = e->switches[i].target_idx;
                if (e->switches[i].kind == 0u && tid < ph->wind_count) {
                    ph->winds[tid].carry_all = true;
                    ph->winds[tid].speed *= 1.45f;
                    ph->winds[tid].r *= 1.25f;
                } else if (e->switches[i].kind == 1u && tid < ph->water_count) {
                    ph->waters[tid].target = ph->waters[tid].y1 - 12.0f;
                } else if (e->switches[i].kind == 2u && tid < e->plat_count) {
                    e->plats[tid].active = true;
                }
                world_stamp_wake(w, e->switches[i].x, e->switches[i].y, 320.0f, 140.0f);
                particles_spawn(pp, e->switches[i].x, e->switches[i].y, 0, 0, 175.0f, 0.65f, 0.55f, 0.98f, 0.92f, 0.92f,
                                3);
                for (int p = 0; p < 12; p++) {
                    float a = ((float)p / 12.0f) * TAU_F;
                    particles_spawn(pp, e->switches[i].x, e->switches[i].y, cosf(a) * 185.0f, sinf(a) * 185.0f, 16.0f,
                                    0.6f, 0.72f, 0.98f, 1.0f, 0.95f, 4);
                }
                break;
            }
        }
    }

    for (uint32_t i = 0; i < e->fish_count; i++) {
        uint8_t k = e->fish[i].kind;
        if (k < 4u || k > 7u)
            continue; /* Winged pollinators replenish mid-air flutter! */
        float ang = time * e->fish[i].f + e->fish[i].ph;
        float fx  = e->fish[i].x + cosf(ang) * e->fish[i].ax;
        float fy  = e->fish[i].y + sinf(ang * 2.0f) * 16.0f;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && b->air_jumps == 0 && hypotf(b->cx - fx, b->cy - fy) < b->R + 34.0f) {
                b->air_jumps = 1;
                e->score += 35 * e->combo;
                e->combo_t = fmaxf(e->combo_t, 2.4f);
                particles_spawn(pp, fx, fy, 0, -60.0f, 75.0f, 0.45f, 1.0f, 0.92f, 0.55f, 0.85f, 3);
                break;
            }
        }
    }

    // 15. Decorative flora sway & Wake pop
    for (uint32_t i = 0; i < e->decor_count; i++) {
        if (!e->decor[i].awake && world_wake_at(w, e->decor[i].x, e->decor[i].y - 10.0f) > 0.5f) {
            e->decor[i].awake = true;
            e->decor[i].wt    = 0.0f;
            e->decor_woken++;
        }
        if (e->decor[i].awake)
            e->decor[i].wt += dt;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            const Body *b  = &ph->bodies[bi];
            float       dx = e->decor[i].x - b->cx, dy = (e->decor[i].y - 24.0f) - b->cy;
            float       rr = b->R + 30.0f;
            if (fabsf(dx) < rr && fabsf(dy) < rr) {
                float d = hypotf(dx, dy);
                if (d < rr) {
                    float push = (1.0f - d / rr) * (dx >= 0.0f ? 1.0f : -1.0f);
                    e->decor[i].bend_v += (push * 22.0f + b->vx_avg * 0.01f) * dt * 20.0f;
                }
            }
        }
        e->decor[i].bend_v += (-e->decor[i].bend * 85.0f - e->decor[i].bend_v * 9.0f) * dt;
        e->decor[i].bend = MU_CLAMP(e->decor[i].bend + e->decor[i].bend_v * dt, -0.85f, 0.85f);
    }

    // 15. Ambient wind, snow, and firefly particles
    e->wind_acc += dt;
    if (e->wind_acc >= 0.08f) {
        e->wind_acc = 0.0f;
        for (uint32_t wi = 0; wi < ph->wind_count; wi++) {
            const WindStream *ws = &ph->winds[wi];
            if (ws->pt_count < 2)
                continue;
            uint32_t seg = mu_pcg32_next_u32(&pp->rng) % (ws->pt_count - 1);
            float    t   = (float)(mu_pcg32_next_u32(&pp->rng) % 100u) * 0.01f;
            float    px  = ws->pts[seg][0] + (ws->pts[seg + 1][0] - ws->pts[seg][0]) * t;
            float    py  = ws->pts[seg][1] + (ws->pts[seg + 1][1] - ws->pts[seg][1]) * t;
            float    dx = ws->pts[seg + 1][0] - ws->pts[seg][0], dy = ws->pts[seg + 1][1] - ws->pts[seg][1];
            float    l   = fmaxf(hypotf(dx, dy), 1.0f);
            float    off = ((float)(mu_pcg32_next_u32(&pp->rng) % 100u) - 50.0f) * 0.014f * ws->r;
            particles_spawn(pp, px - (dy / l) * off, py + (dx / l) * off, (dx / l) * ws->speed * 0.65f,
                            (dy / l) * ws->speed * 0.65f, ws->bubbles ? 11.0f : 14.0f, 0.65f,
                            ws->bubbles ? 0.7f : 0.95f, 0.96f, 1.0f, 0.55f, ws->bubbles ? 0 : 1);
        }
        const Body *lead = physics_leader(ph);
        if (lead) {
            if (w->theme.snow > 0.35f) {
                float sx = lead->cx + ((float)(mu_pcg32_next_u32(&pp->rng) % 1200u) - 600.0f);
                float sy = lead->cy - 420.0f;
                particles_spawn(pp, sx, sy, -35.0f + ph->tilt * 120.0f, 95.0f, 9.0f, 4.5f, 0.96f, 0.98f, 1.0f,
                                0.55f * w->theme.snow, 2);
            } else if ((mu_pcg32_next_u32(&pp->rng) % 2u) == 0u) {
                float fx = lead->cx + ((float)(mu_pcg32_next_u32(&pp->rng) % 1100u) - 550.0f);
                float fy = lead->cy + ((float)(mu_pcg32_next_u32(&pp->rng) % 520u) - 340.0f);
                float vx = ((float)(mu_pcg32_next_u32(&pp->rng) % 60u) - 30.0f);
                float vy = -18.0f - (float)(mu_pcg32_next_u32(&pp->rng) % 24u);
                particles_spawn(pp, fx, fy, vx, vy, 13.0f, 3.2f, 1.0f, 0.92f, 0.62f, 0.45f, 0);
            }
        }
    }
}

void entities_draw_world(const Entities *e, const Physics *ph, const Assets *as, float time, float cam_x, float cam_y,
                         float view_w, float view_h, int layer, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt) {
    float x0 = cam_x - view_w * 0.85f, x1 = cam_x + view_w * 0.85f;
    float y0 = cam_y - view_h * 0.95f, y1 = cam_y + view_h * 0.95f;

    if (layer == 0 || layer == 2) {
        bool  want_fg     = (layer == 2);
        float depth       = want_fg ? 1.28f : 0.55f;
        float parallax_x0 = cam_x * depth - view_w * 0.85f - 640.0f;
        float parallax_x1 = cam_x * depth + view_w * 0.85f + 640.0f;
        float parallax_y0 = cam_y - view_h * 0.95f - 640.0f;
        float parallax_y1 = cam_y + view_h * 0.95f + 640.0f;
        for (uint32_t i = 0; i < e->bg_count; i++) {
            if (e->bg_items[i].fg != want_fg)
                continue;
            float radius = e->bg_items[i].s * 640.0f;
            if (e->bg_items[i].x + radius < parallax_x0 || e->bg_items[i].x - radius > parallax_x1 ||
                e->bg_items[i].y + radius < parallax_y0 || e->bg_items[i].y - radius > parallax_y1)
                continue;
            const AtlasSprite *sp = assets_find(as, e->bg_items[i].spr);
            float              tr = want_fg ? 0.16f : 0.72f;
            float              tg = want_fg ? 0.12f : 0.70f;
            float              tb = want_fg ? 0.24f : 0.84f;
            float              ta = want_fg ? 0.92f : 0.58f;
            float              wf = want_fg ? 2.0f : 0.25f;
            emit_sp(out, cnt, max_cnt, sp, e->bg_items[i].x, e->bg_items[i].y, e->bg_items[i].s, 0.0f, 0.0f, tr, tg, tb,
                    ta, wf, 0.0f, (float)i * 0.13f);
        }
        return;
    }

    // Play-layer flora & props
    for (uint32_t i = 0; i < e->decor_count; i++) {
        float x = e->decor[i].x, y = e->decor[i].y;
        if (x < x0 || x > x1 || y < y0 || y > y1)
            continue;
        const AtlasSprite *sp   = assets_find(as, e->decor[i].spr);
        float              ang  = atan2f(e->decor[i].nx, -e->decor[i].ny);
        float              sway = sinf(time * 1.9f + e->decor[i].seed * 19.0f) * 0.07f;
        float              pop =
            e->decor[i].awake ? (1.0f + 0.14f * expf(-e->decor[i].wt * 5.0f) * sinf(e->decor[i].wt * 14.0f)) : 0.92f;
        float sx = e->decor[i].s * pop;
        emit_sp(out, cnt, max_cnt, sp, x, y, sx, ang, sway + e->decor[i].bend, 1.0f, 1.0f, 1.0f, 1.0f, -1.0f, 0.0f,
                e->decor[i].seed);
    }

    // Signs
    const AtlasSprite *sp_sign = assets_find(as, "sign_stone");
    for (uint32_t i = 0; i < e->sign_count; i++) {
        float x = e->signs[i].x, y = e->signs[i].y;
        if (x < x0 || x > x1)
            continue;
        emit_sp(out, cnt, max_cnt, sp_sign, x, y, e->signs[i].s, 0.0f, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f, e->signs[i].seed);
        const char *iname = "icon_tilt";
        if (strcmp(e->signs[i].kind, "jump") == 0)
            iname = "icon_hop";
        else if (strcmp(e->signs[i].kind, "split") == 0)
            iname = "icon_split";
        else if (strcmp(e->signs[i].kind, "gather") == 0)
            iname = "icon_gather";
        else if (strcmp(e->signs[i].kind, "flutter") == 0)
            iname = "icon_flutter";
        const AtlasSprite *sp_ic = assets_find(as, iname);
        emit_sp(out, cnt, max_cnt, sp_ic, x, y - 64.0f * e->signs[i].s, e->signs[i].s, 0.0f, 0.0f, 1, 1, 1, 0.95f,
                -1.0f, 0.0f, 0.0f);
    }

    // Endless Awakening Shrines
    const AtlasSprite *sp_sh_off = assets_find(as, "shrine_beacon_off");
    const AtlasSprite *sp_sh_on  = assets_find(as, "shrine_beacon_on");
    for (uint32_t i = 0; i < e->check_count; i++) {
        float x = e->checks[i].x, y = e->checks[i].y;
        if (x < x0 || x > x1)
            continue;
        const AtlasSprite *sp = e->checks[i].lit ? sp_sh_on : sp_sh_off;
        float              sc = e->checks[i].lit ? (1.12f + 0.04f * sinf(time * 3.0f)) : 1.0f;
        emit_sp(out, cnt, max_cnt, sp, x, y, sc, 0.0f, 0.0f, 1.05f, 1.02f, 1.0f, 1.0f, 2.0f, 0.0f, 0.0f);
    }

    // Sleepy Plugs
    const AtlasSprite *sp_plug_s = assets_find(as, "plug_sleep");
    const AtlasSprite *sp_plug_a = assets_find(as, "plug_awake");
    for (uint32_t i = 0; i < e->plug_count; i++) {
        if (e->plugs[i].x < x0 || e->plugs[i].x > x1)
            continue;
        const AtlasSprite *sp = e->plugs[i].latched ? sp_plug_a : sp_plug_s;
        float              sc = (e->plugs[i].r * 2.0f) / sp->w;
        emit_sp(out, cnt, max_cnt, sp, e->plugs[i].x, e->plugs[i].y, sc, 0.0f, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f, 0.3f);
    }

    // Floating Lily Pads
    const AtlasSprite *sp_lily = assets_find(as, "lotus_leaf");
    for (uint32_t i = 0; i < e->lily_count; i++) {
        if (!e->lilies[i].active)
            continue;
        float x = e->lilies[i].x, y = e->lilies[i].y;
        if (x < x0 || x > x1)
            continue;
        float sc = (e->lilies[i].r * 2.15f) / fmaxf(sp_lily ? sp_lily->w : 64.0f, 1.0f);
        emit_sp(out, cnt, max_cnt, sp_lily, x, y, sc, e->lilies[i].tilt, 0.0f, 0.96f, 1.05f, 0.96f, 1.0f, 2.0f, 0.0f,
                e->lilies[i].ph);
    }

    // Moving Platforms / Ferries
    const AtlasSprite *sp_plat = assets_find(as, "stepping_stone");
    for (uint32_t i = 0; i < e->plat_count; i++) {
        float x = e->plats[i].x, y = e->plats[i].y;
        if (x < x0 || x > x1)
            continue;
        float sc  = (e->plats[i].r * 2.25f) / fmaxf(sp_plat ? sp_plat->w : 64.0f, 1.0f);
        float dim = e->plats[i].active ? 1.0f : 0.48f;
        emit_sp(out, cnt, max_cnt, sp_plat, x, y, sc, 0.0f, 0.0f, dim, dim * 1.04f, dim * 1.12f, 1.0f, 2.0f, 0.0f,
                e->plats[i].ph);
    }

    // Crystal Chime Switches
    const AtlasSprite *sp_chime = assets_find(as, "bell_cap");
    const AtlasSprite *sp_halo  = assets_find(as, "ring_halo");
    for (uint32_t i = 0; i < e->switch_count; i++) {
        float x = e->switches[i].x, y = e->switches[i].y;
        if (x < x0 || x > x1)
            continue;
        float pulse = e->switches[i].triggered ? 1.08f : (0.94f + 0.06f * sinf(time * 3.8f + e->switches[i].ph));
        if (!e->switches[i].triggered && sp_halo) {
            emit_sp(out, cnt, max_cnt, sp_halo, x, y - 14.0f, 0.72f * pulse, time * 0.8f, 0.0f, 0.55f, 0.95f, 1.0f,
                    0.72f, 2.0f, 0.0f, 0.0f);
        }
        emit_sp(out, cnt, max_cnt, sp_chime, x, y, 0.95f * pulse,
                e->switches[i].triggered ? 0.14f : sinf(time * 2.4f + e->switches[i].ph) * 0.06f, 0.0f,
                e->switches[i].triggered ? 0.82f : 1.08f, 1.05f, 1.12f, 1.0f, 2.0f, e->switches[i].hit_t * 0.45f, 0.0f);
    }

    // Breakable Thin Ice Sheets (visible crystalline bridge indicator)
    const AtlasSprite *sp_ice = assets_find(as, "ice_crystal");
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        if (e->sheets[i].broken || e->sheets[i].x1 < x0 || e->sheets[i].x0 > x1 || !sp_ice)
            continue;
        float span = e->sheets[i].x1 - e->sheets[i].x0;
        int   segs = MU_CLAMP((int)(span / 48.0f), 2, 10);
        for (int s = 0; s < segs; s++) {
            float sx          = e->sheets[i].x0 + ((float)s + 0.5f) * (span / (float)segs);
            float crack_shake = e->sheets[i].crack * sinf(time * 42.0f + (float)s) * 2.5f;
            emit_sp(out, cnt, max_cnt, sp_ice, sx, e->sheets[i].y + crack_shake, 0.72f, 1.57f, 0.0f, 0.88f, 0.98f,
                    1.08f, 0.90f, 2.0f, e->sheets[i].crack * 0.4f, 0.0f);
        }
    }

    // Bouncecaps & Jellies
    const AtlasSprite *sp_cap      = assets_find(as, "bouncecap");
    const AtlasSprite *sp_cap_gold = assets_find(as, "bouncecap_gold");
    const AtlasSprite *sp_jel      = assets_find(as, "jelly");
    const AtlasSprite *sp_jel_em   = assets_find(as, "jelly_emerald");
    for (uint32_t i = 0; i < e->cap_count; i++) {
        if (e->caps[i].x < x0 || e->caps[i].x > x1)
            continue;
        const AtlasSprite *sp =
            e->caps[i].jelly ? (e->caps[i].gold ? sp_jel_em : sp_jel) : (e->caps[i].gold ? sp_cap_gold : sp_cap);
        float sc = (1.0f - e->caps[i].sq * 0.25f) * (e->caps[i].jelly ? 1.0f : 0.92f);
        emit_sp(out, cnt, max_cnt, sp, e->caps[i].x, e->caps[i].y, sc, e->caps[i].a, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f,
                0.2f);
    }

    // Tide Shells
    const AtlasSprite *sp_sh0 = assets_find(as, "tide_shell_closed");
    const AtlasSprite *sp_sh1 = assets_find(as, "tide_shell_open");
    for (uint32_t i = 0; i < e->shell_count; i++) {
        if (e->shells[i].x < x0 || e->shells[i].x > x1)
            continue;
        const AtlasSprite *sp = e->shells[i].open ? sp_sh1 : sp_sh0;
        emit_sp(out, cnt, max_cnt, sp, e->shells[i].x, e->shells[i].y, 1.0f, 0.0f, 0.0f, 1, 1, 1, 1, 2.0f, 0.0f, 0.0f);
    }

    // Form Blooms
    for (uint32_t i = 0; i < e->bloom_count; i++) {
        if (e->blooms[i].x < x0 || e->blooms[i].x > x1)
            continue;
        const char        *bn   = e->blooms[i].type == FORM_PUFF
                                      ? "bloom_puff"
                                      : (e->blooms[i].type == FORM_STONE ? "bloom_stone" : "bloom_ember");
        const AtlasSprite *sp   = assets_find(as, bn);
        float              a    = e->blooms[i].cd > 0.0f ? 0.32f : 1.0f;
        float              sway = sinf(time * 2.2f + e->blooms[i].ph) * 0.06f;
        emit_sp(out, cnt, max_cnt, sp, e->blooms[i].x, e->blooms[i].y, 0.95f, 0.0f, sway, 1, 1, 1, a, 2.0f, 0.0f, 0.0f);
    }

    // Prickles & Thorns
    const AtlasSprite *sp_pr = assets_find(as, "prickle");
    const AtlasSprite *sp_pt = assets_find(as, "prickle_thorns");
    for (uint32_t i = 0; i < e->prickle_count; i++) {
        if (e->prickles[i].x < x0 || e->prickles[i].x > x1)
            continue;
        const AtlasSprite *sp  = e->prickles[i].thorn ? sp_pt : sp_pr;
        float              sc  = (e->prickles[i].r * 2.2f) / sp->w;
        float              rot = e->prickles[i].thorn ? 0.0f : sinf(time * 1.4f + e->prickles[i].ph) * 0.12f;
        emit_sp(out, cnt, max_cnt, sp, e->prickles[i].x, e->prickles[i].y, sc, rot, 0.0f, 1, 1, 1, 1, -1.0f,
                e->prickles[i].hit * 0.4f, 0.0f);
    }

    // Hanging & Falling Icicles
    const AtlasSprite *sp_ic = assets_find(as, "icicle");
    for (uint32_t i = 0; i < e->icicle_count; i++) {
        if (e->icicles[i].state == 3u)
            continue;
        float x = e->icicles[i].fx, y = e->icicles[i].fy;
        if (x < x0 || x > x1)
            continue;
        float sc = e->icicles[i].len / fmaxf(sp_ic->h, 1.0f);
        emit_sp(out, cnt, max_cnt, sp_ic, x, y, sc, 0.0f, 0.0f, 1, 1, 1, 0.96f, -1.0f, 0.0f, 0.0f);
    }

    // Frozen Seeds
    const AtlasSprite *sp_fb = assets_find(as, "frozen_block");
    for (uint32_t i = 0; i < e->frozen_count; i++) {
        if (e->frozens[i].broken || e->frozens[i].x < x0 || e->frozens[i].x > x1)
            continue;
        emit_sp(out, cnt, max_cnt, sp_fb, e->frozens[i].x, e->frozens[i].y, 1.0f, 0.0f, 0.0f, 1, 1, 1, 1, 2.0f,
                e->frozens[i].hit * 0.5f, 0.0f);
    }

    // Sunseeds & Glimmers (normal, sun, prism)
    const AtlasSprite *sp_seed  = assets_find(as, "sunseed");
    const AtlasSprite *sp_glim  = assets_find(as, "glimmer");
    const AtlasSprite *sp_glims = assets_find(as, "glimmer_sun");
    const AtlasSprite *sp_glimp = assets_find(as, "glimmer_prism");
    for (uint32_t i = 0; i < e->seed_count; i++) {
        if (e->seeds[i].taken)
            continue;
        float x = e->seeds[i].x, y = e->seeds[i].y + sinf(time * 2.8f + e->seeds[i].ph) * 5.0f;
        if (x < x0 || x > x1)
            continue;
        emit_sp(out, cnt, max_cnt, sp_seed, x, y, 0.95f, sinf(time * 2.0f + e->seeds[i].ph) * 0.08f, 0.0f, 1.08f, 1.04f,
                0.96f, 1.0f, 2.0f, 0.0f, 0.0f);
    }
    for (uint32_t i = 0; i < e->glim_count; i++) {
        if (e->glims[i].taken)
            continue;
        float x = e->glims[i].x, y = e->glims[i].y + sinf(time * 3.4f + e->glims[i].ph) * 4.0f;
        if (x < x0 || x > x1)
            continue;
        uint8_t            k   = e->glims[i].kind;
        const AtlasSprite *sp  = (k == 2u) ? sp_glimp : ((k == 1u) ? sp_glims : sp_glim);
        float              sc  = (k == 2u) ? 0.95f : 0.85f;
        float              rot = (k == 2u) ? sinf(time * 2.4f + e->glims[i].ph) * 0.14f : 0.0f;
        emit_sp(out, cnt, max_cnt, sp, x, y, sc, rot, 0.0f, 1.08f, 1.1f, 1.1f, 0.96f, 2.0f, 0.0f, 0.0f);
    }

    // Secrets: Moonblossoms (0), Shield Dews (1), & Star Relics (2)
    const AtlasSprite *sp_mb  = assets_find(as, "moonblossom");
    const AtlasSprite *sp_dew = assets_find(as, "shield_dew");
    const AtlasSprite *sp_rel = assets_find(as, "star_relic");
    for (uint32_t i = 0; i < e->secret_count; i++) {
        if (e->secrets[i].x < x0 || e->secrets[i].x > x1)
            continue;
        uint8_t sk = e->secrets[i].kind;
        if (e->secrets[i].found && sk != 0u)
            continue;
        const AtlasSprite *sp = (sk == 1u) ? sp_dew : ((sk == 2u) ? sp_rel : sp_mb);
        float              y  = e->secrets[i].y + (sk != 0u ? sinf(time * 2.6f + (float)i) * 5.0f : 0.0f);
        float              sc = (sk == 0u && e->secrets[i].found) ? 1.15f : 0.96f;
        emit_sp(out, cnt, max_cnt, sp, e->secrets[i].x, y, sc, 0.0f, 0.0f, 1.05f, 1.05f, 1.1f, 1.0f, 2.0f, 0.0f, 0.0f);
    }

    // Living Critters (Reef fish, Koi, Seahorses, Butterflies, Moths, Birds)
    static const char *const CRITTER_SPR[9] = {"fish_a",   "fish_b",         "fish_koi",
                                               "seahorse", "butterfly_gold", "butterfly_blue",
                                               "moth",     "dragonfly",      "bird_silhouette"};
    for (uint32_t i = 0; i < e->fish_count; i++) {
        float ang = time * e->fish[i].f + e->fish[i].ph;
        float fx  = e->fish[i].x + cosf(ang) * e->fish[i].ax;
        if (fx < x0 || fx > x1)
            continue;
        float              fy   = e->fish[i].y + sinf(ang * 2.0f) * 16.0f;
        uint8_t            k    = e->fish[i].kind < 9u ? e->fish[i].kind : 0u;
        const AtlasSprite *sp   = assets_find(as, CRITTER_SPR[k]);
        float              flip = (k <= 2u && sinf(ang) > 0.0f) ? -1.0f : 1.0f;
        float              rot  = (k >= 4u && k <= 7u) ? sinf(time * 7.0f + e->fish[i].ph) * 0.14f : 0.0f;
        if (*cnt < max_cnt) {
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = {fx, fy, sp->w * e->fish[i].s * flip, sp->h * e->fish[i].s},
                .anchor_rot = {sp->ax, sp->ay, rot, 0.0f},
                .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
                .color      = {1, 1, 1, 0.92f},
                .fx         = {k == 8u ? 0.5f : 2.0f, 0.0f, 0.0f, 0.0f},
            };
        }
    }
    (void)ph;
}

/* ============================================================
 * 8. BIOMES, PROCEDURAL JOURNEY DIRECTOR & TERRAIN GENERATOR
 * ============================================================ */

static void hex_lin(const char *hex, float out[3]) {
    unsigned r = 0, g = 0, b = 0;
    if (hex[0] == '#')
        hex++;
    for (int i = 0; i < 6 && hex[i]; i++) {
        char     c = hex[i];
        unsigned v = (c >= '0' && c <= '9')   ? (unsigned)(c - '0')
                     : (c >= 'a' && c <= 'f') ? (unsigned)(c - 'a' + 10)
                     : (c >= 'A' && c <= 'F') ? (unsigned)(c - 'A' + 10)
                                              : 0u;
        if (i < 2)
            r = (r << 4) | v;
        else if (i < 4)
            g = (g << 4) | v;
        else
            b = (b << 4) | v;
    }
    float s[3] = {(float)r / 255.0f, (float)g / 255.0f, (float)b / 255.0f};
    for (int i = 0; i < 3; i++) {
        out[i] = s[i] <= 0.04045f ? s[i] / 12.92f : powf((s[i] + 0.055f) / 1.055f, 2.4f);
    }
}

static void fill_roles(float out[12][3], const char *const hexes[12]) {
    for (int i = 0; i < 12; i++)
        hex_lin(hexes[i], out[i]);
}

static void make_sky(SkyStop *s, const char *top, const char *mid, const char *hor, const char *sun, const char *h0,
                     const char *h1, const char *h2, const char *h3) {
    hex_lin(top, s->top);
    hex_lin(mid, s->mid);
    hex_lin(hor, s->hor);
    hex_lin(sun, s->sun);
    hex_lin(h0, s->hills[0]);
    hex_lin(h1, s->hills[1]);
    hex_lin(h2, s->hills[2]);
    hex_lin(h3, s->hills[3]);
}

void biome_profile(BiomeId id, BiomeProfile *out) {
    memset(out, 0, sizeof *out);
    out->id = id;
    hex_lin("#4ED2C8", out->water_col[0]);
    hex_lin("#1D5C96", out->water_col[1]);
    hex_lin("#ECFFF9", out->water_col[2]);

    switch (id) {
    default:
    case BIOME_GLADE: {
        out->name         = "Lantern Glade";
        out->subtitle     = "Moss Terraces & Blooming Meadows";
        const char *r[12] = {"#A7D666", "#63B586", "#2B827E", "#1F6C74", "#175668", "#F6F4C4",
                             "#A4ECE2", "#58C4B8", "#7A2A5E", "#4E1B48", "#9E4882", "#134B5E"};
        fill_roles(out->roles, r);
        hex_lin("#191436", out->dusk[0]);
        hex_lin("#312B64", out->dusk[1]);
        hex_lin("#5F579C", out->dusk[2]);
        hex_lin("#C5BAE4", out->dusk[3]);
        make_sky(&out->sky_night, "#16143A", "#2D2766", "#645096", "#EAE2F8", "#362F70", "#2A245E", "#211C4E",
                 "#19153F");
        make_sky(&out->sky_rise, "#4E59AC", "#E89AA9", "#FFD58E", "#FFF2C4", "#C688B0", "#9E68A6", "#785096",
                 "#5D4286");
        make_sky(&out->sky_day, "#27BCCB", "#7FDCD2", "#FFF2CC", "#FFF6CF", "#A4E2C8", "#74D2B4", "#46BE9F", "#2BA894");
        float hb[4] = {-32, 36, 104, 172}, ha[4] = {74, 82, 90, 76}, hp[4] = {0.05f, 0.10f, 0.18f, 0.30f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 8.5f;
        out->style[1] = 6.0f;
        out->style[2] = 0.10f;
        out->style[3] = 1.0f;
        hex_lin("#B9C4F4", out->night_tint);
        out->aurora = 0.0f;
        out->snow   = 0.0f;
        break;
    }
    case BIOME_GROTTO: {
        out->name         = "Mushroom Grotto";
        out->subtitle     = "Sporelight Groves & Whispering Fungi";
        const char *r[12] = {"#8FE8C2", "#A283DC", "#8566C8", "#6C50B2", "#573F9A", "#F0E4FF",
                             "#C7B2F6", "#8C74D0", "#4B2C74", "#2F1B54", "#7A58B0", "#40307E"};
        fill_roles(out->roles, r);
        hex_lin("#151132", out->dusk[0]);
        hex_lin("#2C245E", out->dusk[1]);
        hex_lin("#604E9A", out->dusk[2]);
        hex_lin("#CBBBF0", out->dusk[3]);
        make_sky(&out->sky_night, "#130F34", "#271F5A", "#564388", "#E6DCFA", "#32276A", "#271E58", "#1E1748",
                 "#16113A");
        make_sky(&out->sky_rise, "#46489A", "#C484B8", "#FFD0B8", "#FFF0DC", "#9C7AC0", "#7D60AC", "#624A96",
                 "#4B3A82");
        make_sky(&out->sky_day, "#389EC2", "#84D2DC", "#FBEAD8", "#FFF4DC", "#9ED6CC", "#76B8BE", "#5696AA", "#3E7896");
        float hb[4] = {-24, 42, 110, 174}, ha[4] = {62, 74, 80, 70}, hp[4] = {0.05f, 0.10f, 0.18f, 0.29f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 9.0f;
        out->style[1] = 5.5f;
        out->style[2] = 0.09f;
        out->style[3] = 1.0f;
        hex_lin("#C0B6F8", out->night_tint);
        out->aurora = 0.25f;
        out->snow   = 0.0f;
        break;
    }
    case BIOME_REEF: {
        out->name         = "Pearl Tides";
        out->subtitle     = "Tidal Archways & Sunlit Lagoons";
        const char *r[12] = {"#FFF1C2", "#FFD98A", "#F9B56C", "#EF9066", "#DB7060", "#FFFBE6",
                             "#FFE1B0", "#F0907C", "#7E3A72", "#55275C", "#A85C96", "#B8553E"};
        fill_roles(out->roles, r);
        hex_lin("#0B1838", out->dusk[0]);
        hex_lin("#1A3E6A", out->dusk[1]);
        hex_lin("#4288A4", out->dusk[2]);
        hex_lin("#BFE4E6", out->dusk[3]);
        make_sky(&out->sky_night, "#0B1740", "#1B3A6B", "#3F7FA0", "#E4F0FA", "#1C3662", "#162E56", "#11264A",
                 "#0D1F3E");
        make_sky(&out->sky_rise, "#4E6FC0", "#FF9E9E", "#FFE08A", "#FFF0C0", "#B987C4", "#8F6CB8", "#6B5AA8",
                 "#4F4A96");
        make_sky(&out->sky_day, "#3FA9F0", "#8FDDF2", "#FFF6D6", "#FFF8D2", "#A5E6E2", "#74D2CE", "#49BAB6", "#30A09E");
        float hb[4] = {-16, 48, 116, 180}, ha[4] = {46, 60, 72, 66}, hp[4] = {0.04f, 0.08f, 0.15f, 0.27f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 10.0f;
        out->style[1] = 3.0f;
        out->style[2] = 0.06f;
        out->style[3] = 1.1f;
        hex_lin("#58D6D0", out->water_col[0]);
        hex_lin("#2466B0", out->water_col[1]);
        hex_lin("#F2FFFB", out->water_col[2]);
        hex_lin("#A9C8F0", out->night_tint);
        out->aurora = 0.0f;
        out->snow   = 0.0f;
        break;
    }
    case BIOME_CANOPY: {
        out->name         = "Amber Canopy";
        out->subtitle     = "Harvest Breeze & Sunlit Ridges";
        const char *r[12] = {"#FFE680", "#FFB79C", "#FF9486", "#F2767C", "#DC6074", "#FFF6DC",
                             "#FFD8CC", "#F5999A", "#8C3A72", "#5F2658", "#B8649A", "#B4486C"};
        fill_roles(out->roles, r);
        hex_lin("#1D1234", out->dusk[0]);
        hex_lin("#3C265E", out->dusk[1]);
        hex_lin("#7E4D88", out->dusk[2]);
        hex_lin("#DFC0DC", out->dusk[3]);
        make_sky(&out->sky_night, "#1B1238", "#362260", "#6E4380", "#F8DFEE", "#442862", "#341F54", "#271746",
                 "#1D113A");
        make_sky(&out->sky_rise, "#6A4EA4", "#F2948E", "#FFD684", "#FFF4CC", "#D0889C", "#AE6D96", "#8B5488",
                 "#6C4278");
        make_sky(&out->sky_day, "#42A2DA", "#98DCDA", "#FFF0BE", "#FFF8D8", "#DFC6A6", "#C89E96", "#AE7A8C", "#8E5E80");
        float hb[4] = {-28, 40, 108, 176}, ha[4] = {78, 86, 88, 74}, hp[4] = {0.05f, 0.10f, 0.18f, 0.30f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 9.0f;
        out->style[1] = 5.0f;
        out->style[2] = 0.08f;
        out->style[3] = 1.0f;
        hex_lin("#E4B6D6", out->night_tint);
        out->aurora = 0.0f;
        out->snow   = 0.0f;
        break;
    }
    case BIOME_BIOLUME: {
        out->name         = "Deep Biolume";
        out->subtitle     = "Abyssal Gardens & Living Lanterns";
        const char *r[12] = {"#94F6DF", "#46CBBF", "#2EA6B2", "#20809E", "#185C84", "#ECFFFC",
                             "#B4F4EC", "#52B0C4", "#2A4086", "#1B2A60", "#526EC0", "#165E80"};
        fill_roles(out->roles, r);
        hex_lin("#081230", out->dusk[0]);
        hex_lin("#122B56", out->dusk[1]);
        hex_lin("#2A5E8E", out->dusk[2]);
        hex_lin("#9EDCE4", out->dusk[3]);
        make_sky(&out->sky_night, "#081230", "#112854", "#245484", "#D8F6FA", "#163460", "#122A52", "#0E2144",
                 "#0A1836");
        make_sky(&out->sky_rise, "#2C4D94", "#669CC4", "#B6EAE0", "#ECFFF8", "#4E7EA8", "#3A6496", "#2B4E84",
                 "#1F3B70");
        make_sky(&out->sky_day, "#2496B6", "#64D4D6", "#DCFBF4", "#F2FFFA", "#74CEC8", "#50AEBA", "#388EA6", "#287292");
        float hb[4] = {-20, 44, 112, 178}, ha[4] = {60, 72, 78, 68}, hp[4] = {0.04f, 0.09f, 0.16f, 0.28f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 10.5f;
        out->style[1] = 4.0f;
        out->style[2] = 0.07f;
        out->style[3] = 1.05f;
        hex_lin("#6EF2E4", out->water_col[0]);
        hex_lin("#1A529A", out->water_col[1]);
        hex_lin("#ECFFFC", out->water_col[2]);
        hex_lin("#9CD4F8", out->night_tint);
        out->aurora = 0.65f;
        out->snow   = 0.0f;
        break;
    }
    case BIOME_SPIRE: {
        out->name         = "Starlight Spire";
        out->subtitle     = "Aurora Shelves & Frozen Peaks";
        const char *r[12] = {"#FFFFFF", "#DDEBFA", "#A9C9F0", "#7FA7E0", "#5B86CC", "#FFFFFF",
                             "#E3F0FF", "#8FB4E8", "#2E3478", "#1B1D4E", "#5A64B4", "#3E5DA8"};
        fill_roles(out->roles, r);
        hex_lin("#141238", out->dusk[0]);
        hex_lin("#2A2F6E", out->dusk[1]);
        hex_lin("#5F74B8", out->dusk[2]);
        hex_lin("#D8E6FA", out->dusk[3]);
        make_sky(&out->sky_night, "#0E0B30", "#1C2060", "#3A4A90", "#EEF0FF", "#2A2E70", "#222564", "#1B1D56",
                 "#151648");
        make_sky(&out->sky_rise, "#6A5AB0", "#FF9FB0", "#FFE0A0", "#FFF2C8", "#D0A8D6", "#AC8CCA", "#8A70BA",
                 "#6C56A6");
        make_sky(&out->sky_day, "#5CB8F0", "#BCE4F8", "#FFF4E0", "#FFF8DA", "#EAF4FD", "#C8E0F8", "#A0C8EE", "#7EACE0");
        float hb[4] = {-42, 28, 96, 166}, ha[4] = {110, 120, 104, 84}, hp[4] = {0.04f, 0.08f, 0.15f, 0.27f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 15.0f;
        out->style[1] = 8.0f;
        out->style[2] = 0.08f;
        out->style[3] = 1.05f;
        hex_lin("#B4C0F6", out->night_tint);
        out->aurora = 1.0f;
        out->snow   = 1.0f;
        break;
    }
    case BIOME_CRYSTAL: {
        out->name         = "Crystal Cavern";
        out->subtitle     = "Amethyst Arches & Echoing Chimes";
        const char *r[12] = {"#D8F8FF", "#9CE0F4", "#66BCE0", "#4B96CE", "#3B72B6", "#FFFFFF",
                             "#E2FAFF", "#82CBEB", "#3B2E78", "#241B52", "#6B5ABA", "#3262A8"};
        fill_roles(out->roles, r);
        hex_lin("#141038", out->dusk[0]);
        hex_lin("#2E286B", out->dusk[1]);
        hex_lin("#6462B2", out->dusk[2]);
        hex_lin("#DCF0FA", out->dusk[3]);
        make_sky(&out->sky_night, "#110D36", "#231E66", "#4B4696", "#F0EBFF", "#342E7A", "#2A246A", "#201B5A",
                 "#18144A");
        make_sky(&out->sky_rise, "#5F56B0", "#D694D8", "#FFE2CC", "#FFF6E4", "#BC94D8", "#9B78C6", "#7B5EB2",
                 "#60489A");
        make_sky(&out->sky_day, "#56AEE8", "#B4E2FA", "#FFF6EE", "#FFF9EA", "#DCEEFB", "#B8D6F4", "#92BBE8", "#709CD8");
        float hb[4] = {-36, 34, 102, 170}, ha[4] = {96, 104, 96, 80}, hp[4] = {0.04f, 0.09f, 0.16f, 0.28f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 12.5f;
        out->style[1] = 6.0f;
        out->style[2] = 0.08f;
        out->style[3] = 1.05f;
        hex_lin("#C4CEFA", out->night_tint);
        out->aurora = 0.85f;
        out->snow   = 0.35f;
        break;
    }
    case BIOME_SANCTUARY: {
        out->name         = "Dawn Sanctuary";
        out->subtitle     = "Sunlit Lotuses & Sacred Blossoms";
        const char *r[12] = {"#FFF6A6", "#C6EC74", "#99DD68", "#72C962", "#52B366", "#FFFCDC",
                             "#DCF6A6", "#84CF74", "#3F6672", "#2A4656", "#5E8E94", "#32825C"};
        fill_roles(out->roles, r);
        hex_lin("#1E163A", out->dusk[0]);
        hex_lin("#3D306E", out->dusk[1]);
        hex_lin("#7E66A8", out->dusk[2]);
        hex_lin("#E8DAF0", out->dusk[3]);
        make_sky(&out->sky_night, "#1A1440", "#342870", "#6B5298", "#FFF2EC", "#42347E", "#34286E", "#281E5E",
                 "#1E164E");
        make_sky(&out->sky_rise, "#6B68C4", "#F6A8BA", "#FFE49C", "#FFF8D4", "#D8A2BE", "#B484B4", "#8E68A6",
                 "#6E5292");
        make_sky(&out->sky_day, "#38C8D4", "#9CEEE0", "#FFF8D4", "#FFFCE2", "#BCF0CE", "#8EDEC2", "#62C8B2", "#42AE9E");
        float hb[4] = {-26, 42, 110, 176}, ha[4] = {68, 78, 84, 72}, hp[4] = {0.05f, 0.10f, 0.18f, 0.29f};
        float hf[4][4] = {{0.0021f, 1.3f, 0.0057f, 4.0f},
                          {0.0031f, 5.1f, 0.0083f, 0.7f},
                          {0.0043f, 2.6f, 0.0117f, 3.3f},
                          {0.0052f, 0.9f, 0.0139f, 5.2f}};
        memcpy(out->hills_base, hb, sizeof hb);
        memcpy(out->hills_amp, ha, sizeof ha);
        memcpy(out->hills_par, hp, sizeof hp);
        memcpy(out->hills_f, hf, sizeof hf);
        out->style[0] = 8.5f;
        out->style[1] = 6.5f;
        out->style[2] = 0.10f;
        out->style[3] = 1.0f;
        hex_lin("#DCE0FA", out->night_tint);
        out->aurora = 0.45f;
        out->snow   = 0.0f;
        break;
    }
    }
}

void journey_eval_theme_at(const World *w, const WorldGenState *gs, float world_x, LevelTheme *out) {
    (void)gs;
    float u  = (world_x - w->win_x0) / WORLD_CHUNK_W;
    int   ci = MU_CLAMP((int)floorf(u), 0, (int)WORLD_CHUNKS - 1);
    float t  = MU_CLAMP(u - (float)ci, 0.0f, 1.0f);
    t        = t * t * (3.0f - 2.0f * t);

    BiomeProfile A, B;
    biome_profile(w->chunk_biomes[ci], &A);
    biome_profile(w->chunk_biomes[ci + 1], &B);

    memset(out, 0, sizeof *out);
    out->id       = (t < 0.5f) ? A.id : B.id;
    out->name     = (t < 0.5f) ? A.name : B.name;
    out->subtitle = (t < 0.5f) ? A.subtitle : B.subtitle;
    out->w        = w->W;
    out->h        = w->H;
    out->cell     = w->cell;

#define LERP3(dst, a, b)                                                                                               \
    for (int _c = 0; _c < 3; _c++)                                                                                     \
    (dst)[_c] = (a)[_c] + ((b)[_c] - (a)[_c]) * t
    for (int i = 0; i < 4; i++) {
        LERP3(out->dusk[i], A.dusk[i], B.dusk[i]);
        LERP3(out->sky_night.hills[i], A.sky_night.hills[i], B.sky_night.hills[i]);
        LERP3(out->sky_rise.hills[i], A.sky_rise.hills[i], B.sky_rise.hills[i]);
        LERP3(out->sky_day.hills[i], A.sky_day.hills[i], B.sky_day.hills[i]);
        out->hills_base[i] = A.hills_base[i] + (B.hills_base[i] - A.hills_base[i]) * t;
        out->hills_amp[i]  = A.hills_amp[i] + (B.hills_amp[i] - A.hills_amp[i]) * t;
        out->hills_par[i]  = A.hills_par[i] + (B.hills_par[i] - A.hills_par[i]) * t;
        for (int j = 0; j < 4; j++)
            out->hills_f[i][j] = A.hills_f[i][j] + (B.hills_f[i][j] - A.hills_f[i][j]) * t;
        out->style[i] = A.style[i] + (B.style[i] - A.style[i]) * t;
    }
    LERP3(out->sky_night.top, A.sky_night.top, B.sky_night.top);
    LERP3(out->sky_night.mid, A.sky_night.mid, B.sky_night.mid);
    LERP3(out->sky_night.hor, A.sky_night.hor, B.sky_night.hor);
    LERP3(out->sky_night.sun, A.sky_night.sun, B.sky_night.sun);
    LERP3(out->sky_rise.top, A.sky_rise.top, B.sky_rise.top);
    LERP3(out->sky_rise.mid, A.sky_rise.mid, B.sky_rise.mid);
    LERP3(out->sky_rise.hor, A.sky_rise.hor, B.sky_rise.hor);
    LERP3(out->sky_rise.sun, A.sky_rise.sun, B.sky_rise.sun);
    LERP3(out->sky_day.top, A.sky_day.top, B.sky_day.top);
    LERP3(out->sky_day.mid, A.sky_day.mid, B.sky_day.mid);
    LERP3(out->sky_day.hor, A.sky_day.hor, B.sky_day.hor);
    LERP3(out->sky_day.sun, A.sky_day.sun, B.sky_day.sun);
    for (int i = 0; i < 3; i++)
        LERP3(out->water_col[i], A.water_col[i], B.water_col[i]);
    LERP3(out->night_tint, A.night_tint, B.night_tint);
#undef LERP3
    out->aurora = A.aurora + (B.aurora - A.aurora) * t;
    out->snow   = A.snow + (B.snow - A.snow) * t;
}

static void push_pt(float (*pts)[2], uint32_t *n, float x, float y) {
    if (*n >= MAX_GROUND_PTS)
        return;
    if (*n > 0 && x <= pts[*n - 1][0] + 4.0f)
        x = pts[*n - 1][0] + 4.0f;
    pts[*n][0] = x;
    pts[*n][1] = y;
    (*n)++;
}

static void add_seed(Entities *e, float x, float y) {
    if (e->seed_count >= MAX_SEEDS)
        return;
    e->seeds[e->seed_count].x     = x;
    e->seeds[e->seed_count].y     = y;
    e->seeds[e->seed_count].ph    = (float)e->seed_count * 1.4f;
    e->seeds[e->seed_count].taken = false;
    e->seed_count++;
    e->total_seeds++;
}

static void add_glim_k(Entities *e, float x, float y, uint8_t kind) {
    if (e->glim_count >= MAX_GLIMS)
        return;
    e->glims[e->glim_count].x       = x;
    e->glims[e->glim_count].y       = y;
    e->glims[e->glim_count].ph      = (float)e->glim_count * 0.8f;
    e->glims[e->glim_count].taken   = false;
    e->glims[e->glim_count].pull_id = 0;
    e->glims[e->glim_count].pt      = 0.0f;
    e->glims[e->glim_count].kind    = kind;
    e->glim_count++;
    e->total_glims++;
}

static void add_glim_ground(Entities *e, const World *w, float x0, float x1, int n, float h, bool sun_accent) {
    for (int i = 0; i < n; i++) {
        float   t = n == 1 ? 0.5f : (float)i / (float)(n - 1);
        float   x = x0 + (x1 - x0) * t;
        uint8_t k = (sun_accent && (i == n / 2)) ? 1u : 0u;
        add_glim_k(e, x, world_height_at(w, x) - h, k);
    }
}

static void add_glim_arc(Entities *e, float cx, float cy, float r, float a0, float a1, int n, bool prism_peak) {
    for (int i = 0; i < n; i++) {
        float   t = n == 1 ? 0.5f : (float)i / (float)(n - 1);
        float   a = a0 + (a1 - a0) * t;
        uint8_t k = (prism_peak && i == n / 2) ? 2u : ((i == n / 2) ? 1u : 0u);
        add_glim_k(e, cx + cosf(a) * r, cy + sinf(a) * r, k);
    }
}

static void add_cap_k(Entities *e, Physics *ph, const World *w, float x, float y_opt, float ang, float power,
                      bool jelly, bool gold, float bob) {
    if (e->cap_count >= MAX_CAPS || ph->collider_count >= MAX_COLLIDERS)
        return;
    float    y        = y_opt > 0.0f ? y_opt : world_height_at(w, x);
    float    nx       = jelly ? 0.0f : sinf(ang);
    float    ny       = jelly ? -1.0f : -cosf(ang);
    uint32_t ci       = ph->collider_count++;
    ph->colliders[ci] = (Collider){
        .x      = jelly ? x : (x + nx * 50.0f),
        .y      = jelly ? y : (y + ny * 50.0f),
        .r      = jelly ? 54.0f : 72.0f,
        .bounce = gold ? (power * 1.18f) : power,
        .nx     = nx,
        .ny     = ny,
        .active = true,
    };
    e->caps[e->cap_count].x       = x;
    e->caps[e->cap_count].y       = y;
    e->caps[e->cap_count].a       = ang;
    e->caps[e->cap_count].sq      = 0.0f;
    e->caps[e->cap_count].sq_v    = 0.0f;
    e->caps[e->cap_count].col_idx = ci;
    e->caps[e->cap_count].jelly   = jelly;
    e->caps[e->cap_count].gold    = gold;
    e->caps[e->cap_count].y0      = y;
    e->caps[e->cap_count].ph      = (float)e->cap_count * 1.7f;
    e->caps[e->cap_count].bob     = bob;
    e->cap_count++;
}

static void add_lily(Entities *e, Physics *ph, float x, float y, float r, uint32_t pool_idx) {
    if (e->lily_count >= MAX_LILIES || ph->collider_count >= MAX_COLLIDERS)
        return;
    uint32_t ci                       = ph->collider_count++;
    ph->colliders[ci]                 = (Collider){.x = x, .y = y + 12.0f, .r = r, .active = true};
    e->lilies[e->lily_count].x        = x;
    e->lilies[e->lily_count].y0       = y;
    e->lilies[e->lily_count].y        = y;
    e->lilies[e->lily_count].vy       = 0.0f;
    e->lilies[e->lily_count].r        = r;
    e->lilies[e->lily_count].tilt     = 0.0f;
    e->lilies[e->lily_count].ph       = (float)e->lily_count * 1.9f;
    e->lilies[e->lily_count].col_idx  = ci;
    e->lilies[e->lily_count].pool_idx = pool_idx;
    e->lilies[e->lily_count].active   = true;
    e->lily_count++;
}

static uint32_t add_plat(Entities *e, Physics *ph, float x0, float y0, float dx, float dy, float r, float freq,
                         bool active_now) {
    if (e->plat_count >= MAX_PLATS || ph->collider_count >= MAX_COLLIDERS)
        return UINT32_MAX;
    uint32_t ci           = ph->collider_count++;
    ph->colliders[ci]     = (Collider){.x = x0, .y = y0 + 14.0f, .r = r, .active = true};
    uint32_t pid          = e->plat_count++;
    e->plats[pid].x0      = x0;
    e->plats[pid].y0      = y0;
    e->plats[pid].dx      = dx;
    e->plats[pid].dy      = dy;
    e->plats[pid].x       = x0;
    e->plats[pid].y       = y0;
    e->plats[pid].vx      = 0.0f;
    e->plats[pid].vy      = 0.0f;
    e->plats[pid].r       = r;
    e->plats[pid].freq    = freq;
    e->plats[pid].ph      = (float)pid * 1.3f;
    e->plats[pid].col_idx = ci;
    e->plats[pid].kind    = 0u;
    e->plats[pid].active  = active_now;
    return pid;
}

static void add_switch(Entities *e, float x, float y, uint8_t kind, uint32_t target_idx) {
    if (e->switch_count >= MAX_SWITCHES)
        return;
    e->switches[e->switch_count].x          = x;
    e->switches[e->switch_count].y          = y;
    e->switches[e->switch_count].ph         = (float)e->switch_count * 1.5f;
    e->switches[e->switch_count].hit_t      = 0.0f;
    e->switches[e->switch_count].kind       = kind;
    e->switches[e->switch_count].target_idx = target_idx;
    e->switches[e->switch_count].triggered  = false;
    e->switch_count++;
}

static uint32_t add_wind(Physics *ph, const float (*pts)[2], uint32_t n, float r, float speed, bool carry_all,
                         bool bubbles) {
    if (ph->wind_count >= MAX_WINDS)
        return UINT32_MAX;
    uint32_t    idx = ph->wind_count++;
    WindStream *ws  = &ph->winds[idx];
    ws->pt_count    = MU_MIN(n, 48u);
    for (uint32_t i = 0; i < ws->pt_count; i++) {
        ws->pts[i][0] = pts[i][0];
        ws->pts[i][1] = pts[i][1];
    }
    ws->r         = r;
    ws->speed     = speed;
    ws->carry_all = carry_all;
    ws->bubbles   = bubbles;
    return idx;
}

static uint32_t add_water_flow(Physics *ph, float x0, float x1, float y, float y1, float flow_vx) {
    if (ph->water_count >= MAX_WATERS)
        return UINT32_MAX;
    uint32_t idx    = ph->water_count++;
    ph->waters[idx] = (WaterPool){x0, x1, y, y1, y, flow_vx};
    return idx;
}

static void add_prickle(Entities *e, const World *w, float x, float y_opt, float r, bool thorn) {
    if (e->prickle_count >= MAX_PRICKLES)
        return;
    float y                             = y_opt > 0.0f ? y_opt : (world_height_at(w, x) - (thorn ? 18.0f : 28.0f));
    e->prickles[e->prickle_count].x     = x;
    e->prickles[e->prickle_count].y     = y;
    e->prickles[e->prickle_count].r     = r;
    e->prickles[e->prickle_count].ph    = (float)e->prickle_count * 2.1f;
    e->prickles[e->prickle_count].hit   = 0.0f;
    e->prickles[e->prickle_count].thorn = thorn;
    e->prickle_count++;
}

static void add_shell(Entities *e, float x, float y, uint32_t pool_idx, float target_y) {
    if (pool_idx == UINT32_MAX || e->shell_count >= MAX_SHELLS)
        return;
    e->shells[e->shell_count].x        = x;
    e->shells[e->shell_count].y        = y;
    e->shells[e->shell_count].to       = target_y;
    e->shells[e->shell_count].pool_idx = pool_idx;
    e->shells[e->shell_count].open     = false;
    e->shells[e->shell_count].t        = 0.0f;
    e->shell_count++;
}

static void add_bloom(Entities *e, const World *w, FormKind type, float x, float y_opt) {
    if (e->bloom_count >= MAX_BLOOMS)
        return;
    float y                        = y_opt > 0.0f ? y_opt : (world_height_at(w, x) + 4.0f);
    e->blooms[e->bloom_count].x    = x;
    e->blooms[e->bloom_count].y    = y;
    e->blooms[e->bloom_count].cd   = 0.0f;
    e->blooms[e->bloom_count].ph   = (float)e->bloom_count * 2.3f;
    e->blooms[e->bloom_count].type = type;
    e->bloom_count++;
}

static void add_plug(Entities *e, Physics *ph, float x, float y_up, float y_down, float r, int need) {
    if (e->plug_count >= MAX_PLUGS || ph->collider_count >= MAX_COLLIDERS)
        return;
    uint32_t ci                     = ph->collider_count++;
    ph->colliders[ci]               = (Collider){.x = x, .y = y_up, .r = r, .active = true};
    e->plugs[e->plug_count].x       = x;
    e->plugs[e->plug_count].y_up    = y_up;
    e->plugs[e->plug_count].y_down  = y_down;
    e->plugs[e->plug_count].y       = y_up;
    e->plugs[e->plug_count].r       = r;
    e->plugs[e->plug_count].need    = need;
    e->plugs[e->plug_count].load    = 0.0f;
    e->plugs[e->plug_count].eye     = 0.0f;
    e->plugs[e->plug_count].latched = false;
    e->plugs[e->plug_count].col_idx = ci;
    e->plug_count++;
}

static void add_sign(Entities *e, const World *w, const char *kind, float x, float y_opt, float s) {
    if (e->sign_count >= MAX_SIGNS)
        return;
    float y = y_opt > 0.0f ? y_opt : (world_height_at(w, x) + 4.0f);
    snprintf(e->signs[e->sign_count].kind, 16, "%s", kind);
    e->signs[e->sign_count].x    = x;
    e->signs[e->sign_count].y    = y;
    e->signs[e->sign_count].s    = s;
    e->signs[e->sign_count].seed = (float)e->sign_count * 0.37f;
    e->sign_count++;
}

static void add_secret_k(Entities *e, float x, float y, uint8_t kind) {
    if (e->secret_count >= MAX_SECRETS)
        return;
    e->secrets[e->secret_count].x     = x;
    e->secrets[e->secret_count].y     = y;
    e->secrets[e->secret_count].t     = 0.0f;
    e->secrets[e->secret_count].found = false;
    e->secrets[e->secret_count].kind  = kind;
    e->secret_count++;
    if (kind != 1u)
        e->total_secrets++;
}

static void add_shrine(Entities *e, const World *w, float x, BiomeId biome, uint32_t dist_m) {
    if (e->check_count >= MAX_CHECKS)
        return;
    e->checks[e->check_count].x      = x;
    e->checks[e->check_count].y      = world_height_at(w, x) + 4.0f;
    e->checks[e->check_count].lit    = false;
    e->checks[e->check_count].t      = 0.0f;
    e->checks[e->check_count].biome  = biome;
    e->checks[e->check_count].dist_m = dist_m;
    e->check_count++;
}

static void add_thin_ice(Entities *e, Physics *ph, float x0, float x1, float y, int need) {
    if (e->sheet_count >= MAX_SHEETS)
        return;
    uint32_t start = ph->collider_count;
    for (float x = x0; x <= x1 + 1.0f && ph->collider_count < MAX_COLLIDERS; x += 40.0f) {
        ph->colliders[ph->collider_count++] =
            (Collider){.x = x, .y = y + 60.0f, .r = 60.0f, .slick = true, .active = true};
    }
    e->sheets[e->sheet_count].x0        = x0;
    e->sheets[e->sheet_count].x1        = x1;
    e->sheets[e->sheet_count].y         = y;
    e->sheets[e->sheet_count].need      = need;
    e->sheets[e->sheet_count].col_start = start;
    e->sheets[e->sheet_count].col_count = ph->collider_count - start;
    e->sheets[e->sheet_count].crack     = 0.0f;
    e->sheets[e->sheet_count].broken    = false;
    e->sheet_count++;
}

static void add_icicle(Entities *e, float x, float y, float len) {
    if (e->icicle_count >= MAX_ICICLES)
        return;
    e->icicles[e->icicle_count].x     = x;
    e->icicles[e->icicle_count].y     = y;
    e->icicles[e->icicle_count].len   = len;
    e->icicles[e->icicle_count].ph    = (float)e->icicle_count * 1.1f;
    e->icicles[e->icicle_count].t     = 0.0f;
    e->icicles[e->icicle_count].fx    = x;
    e->icicles[e->icicle_count].fy    = y;
    e->icicles[e->icicle_count].vx    = 0.0f;
    e->icicles[e->icicle_count].vy    = 0.0f;
    e->icicles[e->icicle_count].state = 0u;
    e->icicle_count++;
}

static void add_frozen(Entities *e, Physics *ph, float x, float y) {
    if (e->frozen_count >= MAX_FROZEN || ph->collider_count >= MAX_COLLIDERS)
        return;
    uint32_t ci                         = ph->collider_count++;
    ph->colliders[ci]                   = (Collider){.x = x, .y = y, .r = 38.0f, .slick = true, .active = true};
    e->frozens[e->frozen_count].x       = x;
    e->frozens[e->frozen_count].y       = y;
    e->frozens[e->frozen_count].hp      = 2.0f;
    e->frozens[e->frozen_count].hp0     = 2.0f;
    e->frozens[e->frozen_count].hit     = 0.0f;
    e->frozens[e->frozen_count].cd      = 0.0f;
    e->frozens[e->frozen_count].col_idx = ci;
    e->frozens[e->frozen_count].broken  = false;
    e->frozen_count++;
    e->total_seeds++;
}

static void add_critter(Entities *e, float x, float y, float ax, float f, float ph, float s, uint8_t kind) {
    if (e->fish_count >= MAX_FISH)
        return;
    e->fish[e->fish_count].x    = x;
    e->fish[e->fish_count].y    = y;
    e->fish[e->fish_count].ax   = ax;
    e->fish[e->fish_count].f    = f;
    e->fish[e->fish_count].ph   = ph;
    e->fish[e->fish_count].s    = s;
    e->fish[e->fish_count].kind = kind;
    e->fish_count++;
}

static void add_decor(Entities *e, const char *spr, float x, float y, float nx, float ny, float s, float seed,
                      bool front, bool hang) {
    if (e->decor_count >= MAX_DECOR)
        return;
    snprintf(e->decor[e->decor_count].spr, 32, "%s", spr);
    e->decor[e->decor_count].x      = x - nx * 3.0f;
    e->decor[e->decor_count].y      = y - ny * 3.0f;
    e->decor[e->decor_count].nx     = nx;
    e->decor[e->decor_count].ny     = ny;
    e->decor[e->decor_count].s      = s;
    e->decor[e->decor_count].seed   = seed;
    e->decor[e->decor_count].front  = front;
    e->decor[e->decor_count].hang   = hang;
    e->decor[e->decor_count].awake  = false;
    e->decor[e->decor_count].wt     = 0.0f;
    e->decor[e->decor_count].bend   = 0.0f;
    e->decor[e->decor_count].bend_v = 0.0f;
    e->decor_count++;
}

static void add_bg_item(Entities *e, const char *spr, float x, float y, float s, float depth, bool fg) {
    if (e->bg_count >= MAX_BG_ITEMS)
        return;
    snprintf(e->bg_items[e->bg_count].spr, 32, "%s", spr);
    e->bg_items[e->bg_count].x     = x;
    e->bg_items[e->bg_count].y     = y;
    e->bg_items[e->bg_count].s     = s;
    e->bg_items[e->bg_count].depth = depth;
    e->bg_items[e->bg_count].fg    = fg;
    e->bg_count++;
}

static const char *pick_biome_flora(BiomeId b, uint32_t r) {
    switch (b) {
    default:
    case BIOME_GLADE: {
        static const char *const F[] = {"moss_tuft",       "fern_tall",       "fern_curl",       "reed",
                                        "wildflower_rose", "wildflower_gold", "wildflower_iris", "wildflower_bluebell",
                                        "clover_patch",    "dandelion_puff",  "dew_grass_a",     "dew_grass_b",
                                        "berry_bush",      "tall_grass_tuft", "sprout_twin",     "pebble_cluster"};
        return F[r % 16u];
    }
    case BIOME_GROTTO: {
        static const char *const F[] = {
            "glow_mushroom",       "shroom_tall_cyan", "shroom_amber", "shroom_violet", "shroom_parasol",
            "shroom_tiny_cluster", "spore_pod",        "fern_curl",    "moss_rock_b",   "moon_fern"};
        return F[r % 10u];
    }
    case BIOME_REEF: {
        static const char *const F[] = {"coral_branch",  "coral_brain",      "coral_staghorn",   "coral_tube",
                                        "coral_plate",   "sea_anemone_rose", "sea_anemone_teal", "kelp",
                                        "kelp_ribbon",   "sea_fan",          "conch_shell",      "starfish_coral",
                                        "starfish_gold", "pearl_oyster",     "sea_sponge"};
        return F[r % 15u];
    }
    case BIOME_CANOPY: {
        static const char *const F[] = {"amber_leaf_branch", "autumn_fern", "bamboo_stalk",   "bamboo_shoot",
                                        "thistle_plume",     "sun_reed",    "reed",           "wildflower_gold",
                                        "moss_rock_a",       "hollow_log",  "amber_gem_flora"};
        return F[r % 11u];
    }
    case BIOME_BIOLUME: {
        static const char *const F[] = {"sea_anemone_teal", "shroom_tall_cyan", "spore_pod",
                                        "glow_mushroom",    "kelp_ribbon",      "sea_fan",
                                        "coral_staghorn",   "moon_fern",        "aurora_flower"};
        return F[r % 9u];
    }
    case BIOME_SPIRE: {
        static const char *const F[] = {"pine_snow",  "pine_sapling", "frost_fern",      "snow_mound", "snow_lantern",
                                        "ice_pillar", "frost_grass",  "ice_shard_small", "snow_fern",  "aurora_flower"};
        return F[r % 10u];
    }
    case BIOME_CRYSTAL: {
        static const char *const F[] = {"crystal_cluster", "crystal_amethyst", "crystal_gold",
                                        "ice_shard_small", "aurora_flower",    "glow_mushroom",
                                        "frost_fern",      "shroom_violet",    "moss_rock_b"};
        return F[r % 9u];
    }
    case BIOME_SANCTUARY: {
        static const char *const F[] = {"wildflower_rose", "wildflower_gold",    "wildflower_iris", "lotus_flower",
                                        "aurora_flower",   "dawn_petal_cluster", "bamboo_shoot",    "dandelion_puff",
                                        "sprout_twin",     "dew_grass_a"};
        return F[r % 10u];
    }
    }
}

static void scatter_chunk_flora(Entities *e, const World *w, mu_pcg32 *rng, BiomeId biome, float x0, float x1) {
    float step = 34.0f;
    for (float x = x0 + 28.0f; x < x1 - 24.0f; x += step) {
        float y = world_height_at(w, x);
        float nx, ny;
        world_grad(w, x, y - 6.0f, &nx, &ny);
        if (ny > -0.68f)
            continue;

        uint32_t roll = mu_pcg32_next_u32(rng) % 100u;
        if (roll < 18u)
            continue;
        float       sc   = 0.72f + (float)(mu_pcg32_next_u32(rng) % 48u) * 0.01f;
        float       seed = (float)(mu_pcg32_next_u32(rng) % 1000u) * 0.001f;
        const char *spr  = pick_biome_flora(biome, mu_pcg32_next_u32(rng));
        add_decor(e, spr, x, y, nx, ny, sc, seed, false, false);
    }

    // Architectural landmarks & parallax framing layers
    uint32_t p_roll = mu_pcg32_next_u32(rng) % 100u;
    float    lx     = x0 + 260.0f + (float)(mu_pcg32_next_u32(rng) % 520u);
    float    ly     = world_height_at(w, lx);
    if (biome == BIOME_GLADE || biome == BIOME_CANOPY || biome == BIOME_SANCTUARY) {
        if (p_roll < 55u)
            add_decor(e, "lantern_post", lx, ly + 4.0f, 0, -1, 0.96f, 0.2f, false, false);
        else
            add_decor(e, "broken_pillar", lx, ly + 4.0f, 0, -1, 0.92f, 0.3f, false, false);
        add_bg_item(e, "fg_fern", lx * 0.55f + 120.0f, ly + 22.0f, 1.38f, 0.55f, false);
        if (p_roll < 35u)
            add_bg_item(e, "fg_fern", lx * 1.28f + 160.0f, ly + 60.0f, 1.65f, 1.28f, true);
    } else if (biome == BIOME_REEF || biome == BIOME_BIOLUME) {
        if (p_roll < 45u)
            add_decor(e, "anchor_relic", lx, ly + 4.0f, 0, -1, 0.95f, 0.4f, false, false);
        else
            add_decor(e, "coral_staghorn", lx, ly + 4.0f, 0, -1, 1.15f, 0.4f, false, false);
        add_bg_item(e, "fg_kelp", lx * 0.55f + 80.0f, ly + 28.0f, 1.42f, 0.55f, false);
    } else if (biome == BIOME_SPIRE || biome == BIOME_CRYSTAL) {
        if (p_roll < 50u)
            add_decor(e, "ruin_obelisk", lx, ly + 4.0f, 0, -1, 0.96f, 0.5f, false, false);
        else
            add_decor(e, "crystal_arch", lx, ly + 6.0f, 0, -1, 1.02f, 0.5f, false, false);
        add_bg_item(e, "pine_dark", lx * 0.55f + 100.0f, ly + 26.0f, 1.42f, 0.55f, false);
    } else {
        add_decor(e, "mycelium_arch", lx, ly + 6.0f, 0, -1, 1.04f, 0.6f, false, false);
        add_bg_item(e, "fg_fern", lx * 0.55f + 140.0f, ly + 28.0f, 1.32f, 0.55f, false);
    }

    // Living aerial critters (butterflies, moths, birds)
    if (biome == BIOME_GLADE || biome == BIOME_CANOPY || biome == BIOME_SANCTUARY) {
        float bx = x0 + 300.0f + (float)(mu_pcg32_next_u32(rng) % 450u);
        float by = world_height_at(w, bx) - 95.0f;
        add_critter(e, bx, by, 55.0f, 0.9f, (float)(mu_pcg32_next_u32(rng) % 10u), 0.9f,
                    (mu_pcg32_next_u32(rng) % 2u) ? 4u : 5u);
    } else if (biome == BIOME_GROTTO || biome == BIOME_BIOLUME) {
        float bx = x0 + 320.0f + (float)(mu_pcg32_next_u32(rng) % 420u);
        float by = world_height_at(w, bx) - 110.0f;
        add_critter(e, bx, by, 42.0f, 1.1f, (float)(mu_pcg32_next_u32(rng) % 10u), 0.85f, 6u);
    } else if (biome == BIOME_SPIRE) {
        float bx = x0 + 400.0f;
        float by = world_height_at(w, bx) - 240.0f;
        add_critter(e, bx, by, 120.0f, 0.45f, 1.0f, 1.0f, 8u);
    }
}

typedef enum EncounterKind {
    ENC_OPEN_CRUISE = 0,
    ENC_ELASTIC_SLALOM,
    ENC_CAVERN_VAULT,
    ENC_LILY_CROSSING,
    ENC_CHIME_FERRY,
    ENC_GLACIER_LAUNCH,
    ENC_BUTTERFLY_SKYWAY,
    ENC_TIDAL_LOCK,
    ENC_GALE_ASCENT,
    ENC_DUAL_BRIDGE,
    ENC_BRITTLE_DROP,
    ENC_SHRINE_SANCTUM,
    ENC_COUNT
} EncounterKind;

/* Helper: emit C1 continuous cubic Hermite spline with optional organic FBM perturbation */
static void push_hermite_span(float (*pts)[2], uint32_t *n, float x0, float y0, float m0, float x1, float y1, float m1,
                              int segs, uint32_t fbm_seed, float fbm_amp) {
    float span = fmaxf(x1 - x0, 1.0f);
    for (int s = 1; s <= segs; s++) {
        float t  = (float)s / (float)segs;
        float t2 = t * t, t3 = t2 * t;
        float h00 = 2.0f * t3 - 3.0f * t2 + 1.0f;
        float h10 = t3 - 2.0f * t2 + t;
        float h01 = -2.0f * t3 + 3.0f * t2;
        float h11 = t3 - t2;
        float x   = x0 + span * t;
        float y   = h00 * y0 + h10 * span * m0 + h01 * y1 + h11 * span * m1;
        if (fbm_amp > 0.1f && s > 0 && s < segs) {
            float env  = sinf(t * PI_F);
            float nval = mu_noise_fbm2(mu_noise_perlin2, x * 0.0022f, 0.37f, fbm_seed, 3, 2.0f, 0.5f);
            y += nval * fbm_amp * env;
        }
        push_pt(pts, n, x, MU_CLAMP(y, 760.0f, WORLD_H - 280.0f));
    }
}

/* Hierarchical Biome Director: guarantees non-repetitive contrasts & varied mechanics */
static BiomeId biome_director_advance(WorldGenState *gs, mu_pcg32 *rng) {
    if (gs->biome_rem > 0u) {
        gs->biome_rem--;
        return gs->cur_biome;
    }
    static const uint8_t aquatic_or_cave[BIOME_COUNT] = {0, 1, 1, 0, 1, 0, 1, 0};
    uint8_t              cur_open                     = aquatic_or_cave[gs->cur_biome];
    BiomeId              best                         = gs->cur_biome;
    int                  best_score                   = -999;

    for (int cand = 0; cand < (int)BIOME_COUNT; cand++) {
        BiomeId b = (BiomeId)cand;
        if (b == gs->cur_biome)
            continue;
        int score = (int)(mu_pcg32_next_u32(rng) % 35u);
        for (int h = 0; h < 3; h++) {
            if (gs->recent_biomes[h] == b)
                score -= (3 - h) * 32;
        }
        /* Encourage contrasting open-sky vs underground/water mood shifts */
        if (aquatic_or_cave[b] != cur_open)
            score += 28;
        if (score > best_score) {
            best_score = score;
            best       = b;
        }
    }
    gs->recent_biomes[2] = gs->recent_biomes[1];
    gs->recent_biomes[1] = gs->recent_biomes[0];
    gs->recent_biomes[0] = gs->cur_biome;
    gs->cur_biome        = best;
    gs->biome_rem        = 3u + (mu_pcg32_next_u32(rng) % 2u); /* 3..4 chunks before transition */
    gs->biome_rem--;
    return gs->cur_biome;
}

/* Hierarchical Journey + Encounter Composer */
static EncounterKind encounter_composer_select(WorldGenState *gs, const Physics *ph, const Entities *e, BiomeId biome,
                                               uint64_t gchunk, mu_pcg32 *rng) {
    if (gchunk == 0u)
        return ENC_OPEN_CRUISE;

    /* Update adaptive performance & tension model */
    int delta_hurts = 0;
    (void)ph;
    if (e->ev_hurt)
        gs->hurts_window++;
    float skill_target = MU_CLAMP(0.55f + (float)(e->combo - 1) * 0.08f - (float)gs->hurts_window * 0.16f, 0.15f, 1.0f);
    gs->player_skill += (skill_target - gs->player_skill) * 0.25f;
    if ((gchunk % 3u) == 0u)
        gs->hurts_window = 0;

    float wave  = 0.5f + 0.45f * sinf((float)gchunk * 0.78f);
    gs->tension = MU_CLAMP(wave * (0.45f + 0.55f * gs->player_skill), 0.12f, 0.96f);

    if (gs->chunks_since_shrine >= 8u) {
        gs->chunks_since_shrine = 0u;
        gs->multi_rem           = 0u;
        return ENC_SHRINE_SANCTUM;
    }
    gs->chunks_since_shrine++;

    if (gs->multi_rem > 0u) {
        gs->multi_rem--;
        return (EncounterKind)gs->active_enc;
    }

    int best_enc   = ENC_OPEN_CRUISE;
    int best_score = -9999;
    for (int k = 0; k < (int)ENC_SHRINE_SANCTUM; k++) {
        EncounterKind ek = (EncounterKind)k;
        int           w  = 40 + (int)(mu_pcg32_next_u32(rng) % 36u);

        /* History penalty prevents consecutive/nearby repetition */
        for (int h = 0; h < 4; h++) {
            if (gs->recent_enc[h] == (uint32_t)ek)
                w -= (4 - h) * 55;
        }
        /* Biome synergy bonuses */
        if (biome == BIOME_GLADE || biome == BIOME_CANOPY || biome == BIOME_SANCTUARY) {
            if (ek == ENC_BUTTERFLY_SKYWAY || ek == ENC_CHIME_FERRY || ek == ENC_DUAL_BRIDGE || ek == ENC_OPEN_CRUISE)
                w += 32;
            if (ek == ENC_BRITTLE_DROP || ek == ENC_GLACIER_LAUNCH)
                w -= 35;
        } else if (biome == BIOME_REEF) {
            if (ek == ENC_LILY_CROSSING || ek == ENC_TIDAL_LOCK || ek == ENC_ELASTIC_SLALOM)
                w += 42;
            if (ek == ENC_GLACIER_LAUNCH)
                w -= 40;
        } else if (biome == BIOME_BIOLUME || biome == BIOME_GROTTO) {
            if (ek == ENC_CAVERN_VAULT || ek == ENC_ELASTIC_SLALOM || ek == ENC_TIDAL_LOCK || ek == ENC_CHIME_FERRY)
                w += 36;
        } else { /* SPIRE & CRYSTAL */
            if (ek == ENC_GLACIER_LAUNCH || ek == ENC_BRITTLE_DROP || ek == ENC_GALE_ASCENT || ek == ENC_CHIME_FERRY)
                w += 38;
        }

        /* Tension curve pacing */
        bool chill = (ek == ENC_OPEN_CRUISE || ek == ENC_LILY_CROSSING || ek == ENC_BUTTERFLY_SKYWAY);
        if (gs->tension < 0.42f && chill)
            w += 30;
        if (gs->tension > 0.65f && !chill)
            w += 26;

        if (w > best_score) {
            best_score = w;
            best_enc   = ek;
        }
    }
    (void)delta_hurts;

    gs->recent_enc[3] = gs->recent_enc[2];
    gs->recent_enc[2] = gs->recent_enc[1];
    gs->recent_enc[1] = gs->recent_enc[0];
    gs->recent_enc[0] = (uint32_t)best_enc;
    gs->active_enc    = (uint32_t)best_enc;
    gs->last_arch     = (uint32_t)best_enc;

    /* Occasional 2-chunk multi-span flow for open hills / skyway / glacier vistas */
    if ((best_enc == ENC_OPEN_CRUISE || best_enc == ENC_BUTTERFLY_SKYWAY) && gs->chunks_since_shrine < 7u &&
        (mu_pcg32_next_u32(rng) % 3u) == 0u) {
        gs->multi_rem = 1u;
    }
    return (EncounterKind)best_enc;
}

/* Validation pass: enforces hazard fairness, safe landing aprons & ceiling clearance */
static void validate_chunk_encounters(Entities *e, const World *w, float x0, float x1) {
    /* Ensure prickles never sit right on entry seam or directly atop a bounce pad */
    for (uint32_t i = 0; i < e->prickle_count; i++) {
        float px = e->prickles[i].x;
        if (px < x0 || px > x1)
            continue;
        if (px < x0 + 95.0f)
            e->prickles[i].x = x0 + 115.0f;
        for (uint32_t ci = 0; ci < e->cap_count; ci++) {
            if (fabsf(e->caps[ci].x - e->prickles[i].x) < 76.0f) {
                e->prickles[i].x += 92.0f;
                e->prickles[i].y = world_height_at(w, e->prickles[i].x) - (e->prickles[i].thorn ? 18.0f : 28.0f);
            }
        }
    }
    /* Ensure seeds & switches never bury inside SDF rock */
    for (uint32_t i = 0; i < e->seed_count; i++) {
        if (e->seeds[i].x < x0 || e->seeds[i].x > x1)
            continue;
        float d = world_sdf(w, e->seeds[i].x, e->seeds[i].y);
        if (d < 22.0f)
            e->seeds[i].y -= (26.0f - d);
    }
    for (uint32_t i = 0; i < e->switch_count; i++) {
        if (e->switches[i].x < x0 || e->switches[i].x > x1)
            continue;
        float d = world_sdf(w, e->switches[i].x, e->switches[i].y);
        if (d < 22.0f)
            e->switches[i].y -= (26.0f - d);
    }
}

static void generate_local_chunk(World *w, Physics *ph, Entities *e, WorldGenState *gs, uint32_t local_chunk) {
    uint64_t gchunk = w->chunk_idx + (uint64_t)local_chunk;
    float    x0     = w->win_x0 + (float)local_chunk * WORLD_CHUNK_W;
    float    x1     = x0 + WORLD_CHUNK_W;

    mu_pcg32 rng;
    mu_pcg32_init(&rng, gs->seed ^ (gchunk * 0x9E3779B97F4A7C15ULL), (gchunk * 31u) + 13u);
    uint32_t nseed = (uint32_t)(gs->seed ^ (gchunk * 2654435761u));

    BiomeId biome                = (gchunk < 2u) ? BIOME_GLADE : biome_director_advance(gs, &rng);
    w->chunk_biomes[local_chunk] = biome;
    if (local_chunk == WORLD_CHUNKS - 1u) {
        w->chunk_biomes[WORLD_CHUNKS] = biome;
    }

    EncounterKind enc     = encounter_composer_select(gs, ph, e, biome, gchunk, &rng);
    float         diff    = MU_CLAMP(0.25f + gs->tension * 0.75f, 0.15f, 1.0f);
    float         y_start = gs->cur_y;
    float         m_start = gs->end_slope;
    float         cur_y   = y_start;
    float         m_end   = 0.0f;

    float    pts[MAX_GROUND_PTS][2];
    uint32_t pt_n = 0;

    /* Terrain Generator: C1 continuous Hermite contours (NO flat chunk-border plateaus!) */
    if (gchunk == 0u) {
        push_pt(pts, &pt_n, x0 - 40.0f, 720.0f);
        push_pt(pts, &pt_n, x0 + 160.0f, 720.0f);
        push_hermite_span(pts, &pt_n, x0 + 160.0f, 720.0f, 0.15f, x0 + 340.0f, y_start, 0.04f, 6, nseed, 10.0f);
        cur_y = y_start - 32.0f;
        m_end = -0.06f;
        push_hermite_span(pts, &pt_n, x0 + 340.0f, y_start, 0.04f, x1 + 48.0f, cur_y, m_end, 14, nseed + 7u, 26.0f);
    } else {
        push_pt(pts, &pt_n, x0 - 48.0f, y_start - 48.0f * m_start);
        push_pt(pts, &pt_n, x0, y_start);

        if (enc == ENC_OPEN_CRUISE || enc == ENC_BUTTERFLY_SKYWAY) {
            float mid_y = MU_CLAMP(y_start + (((mu_pcg32_next_u32(&rng) % 2u) ? -140.0f : 120.0f)), 1040.0f, 1780.0f);
            cur_y       = MU_CLAMP(mid_y + ((enc == ENC_BUTTERFLY_SKYWAY) ? -75.0f : 45.0f), 1020.0f, 1740.0f);
            m_end       = ((float)(mu_pcg32_next_u32(&rng) % 40u) - 20.0f) * 0.004f;
            float amp   = (enc == ENC_BUTTERFLY_SKYWAY) ? 48.0f : 86.0f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 520.0f, mid_y, 0.0f, 10, nseed, amp);
            push_hermite_span(pts, &pt_n, x0 + 520.0f, mid_y, 0.0f, x1, cur_y, m_end, 10, nseed + 11u, amp);
        } else if (enc == ENC_ELASTIC_SLALOM) {
            float dip = MU_CLAMP(y_start + 170.0f, 1260.0f, 1880.0f);
            cur_y     = MU_CLAMP(y_start - 95.0f, 1020.0f, 1660.0f);
            m_end     = -0.05f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 480.0f, dip, 0.02f, 10, nseed, 28.0f);
            push_hermite_span(pts, &pt_n, x0 + 480.0f, dip, 0.02f, x1, cur_y, m_end, 10, nseed + 3u, 24.0f);
        } else if (enc == ENC_CAVERN_VAULT) {
            float ridge = MU_CLAMP(y_start - 200.0f, 940.0f, 1520.0f);
            cur_y       = MU_CLAMP(ridge + 65.0f, 980.0f, 1620.0f);
            m_end       = 0.03f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 300.0f, ridge, 0.0f, 8, nseed, 18.0f);
            push_hermite_span(pts, &pt_n, x0 + 300.0f, ridge, 0.0f, x1, cur_y, m_end, 12, nseed + 5u, 22.0f);
        } else if (enc == ENC_LILY_CROSSING || enc == ENC_TIDAL_LOCK) {
            float rim = MU_CLAMP(y_start, 1140.0f, 1600.0f);
            float bot = rim + 275.0f;
            cur_y     = rim;
            m_end     = -0.04f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 250.0f, bot, 0.22f, 7, nseed, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 250.0f, bot, 0.0f, x0 + 660.0f, bot + 10.0f, 0.0f, 7, nseed + 1u, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 660.0f, bot + 10.f, -0.22f, x1, cur_y, m_end, 8, nseed + 2u, 10.0f);
        } else if (enc == ENC_CHIME_FERRY) {
            float chasm = MU_CLAMP(y_start + 320.0f, 1520.0f, WORLD_H - 260.0f);
            cur_y       = MU_CLAMP(y_start - 36.0f, 1080.0f, 1660.0f);
            m_end       = 0.0f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 240.0f, y_start + 12.0f, 0.08f, 6, nseed, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 240.0f, y_start + 12.0f, 0.30f, x0 + 500.0f, chasm, 0.0f, 6, nseed + 1u,
                              10.0f);
            push_hermite_span(pts, &pt_n, x0 + 500.0f, chasm, 0.0f, x0 + 780.0f, cur_y, -0.20f, 6, nseed + 2u, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 780.0f, cur_y, -0.08f, x1, cur_y, m_end, 4, nseed + 3u, 8.0f);
        } else if (enc == ENC_GLACIER_LAUNCH) {
            float peak = MU_CLAMP(y_start - 140.0f, 960.0f, 1500.0f);
            float bot  = MU_CLAMP(peak + 390.0f, 1380.0f, 1940.0f);
            cur_y      = bot - 82.0f;
            m_end      = -0.16f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 180.0f, peak, 0.0f, 6, nseed, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 180.0f, peak, 0.15f, x0 + 690.0f, bot, 0.0f, 10, nseed + 1u, 14.0f);
            push_hermite_span(pts, &pt_n, x0 + 690.0f, bot, -0.05f, x1, cur_y, m_end, 6, nseed + 2u, 8.0f);
        } else if (enc == ENC_BRITTLE_DROP) {
            float rim = MU_CLAMP(y_start, 1120.0f, 1640.0f);
            float pit = rim + 370.0f;
            cur_y     = rim;
            m_end     = 0.0f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 240.0f, rim + 10.0f, 0.0f, 5, nseed, 10.0f);
            push_hermite_span(pts, &pt_n, x0 + 240.0f, rim + 10.0f, 0.3f, x0 + 500.0f, pit, 0.0f, 7, nseed + 1u, 12.0f);
            push_hermite_span(pts, &pt_n, x0 + 500.0f, pit, 0.0f, x0 + 780.0f, rim, -0.3f, 7, nseed + 2u, 12.0f);
            push_hermite_span(pts, &pt_n, x0 + 780.0f, rim, 0.0f, x1, cur_y, m_end, 4, nseed + 3u, 8.0f);
        } else if (enc == ENC_GALE_ASCENT) {
            float low = MU_CLAMP(y_start + 160.0f, 1340.0f, 1940.0f);
            cur_y     = MU_CLAMP(low - 380.0f, 940.0f, 1520.0f);
            m_end     = -0.04f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 460.0f, low, 0.0f, 9, nseed, 16.0f);
            push_hermite_span(pts, &pt_n, x0 + 460.0f, low, -0.1f, x1, cur_y, m_end, 11, nseed + 3u, 22.0f);
        } else if (enc == ENC_DUAL_BRIDGE) {
            float bot = MU_CLAMP(y_start + 150.0f, 1280.0f, 1840.0f);
            cur_y     = MU_CLAMP(y_start, 1120.0f, 1700.0f);
            m_end     = 0.02f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 500.0f, bot, 0.0f, 10, nseed, 18.0f);
            push_hermite_span(pts, &pt_n, x0 + 500.0f, bot, 0.0f, x1, cur_y, m_end, 10, nseed + 2u, 18.0f);
        } else { /* ENC_SHRINE_SANCTUM */
            cur_y = MU_CLAMP(y_start * 0.55f + 1420.0f * 0.45f, 1180.0f, 1660.0f);
            m_end = 0.0f;
            push_hermite_span(pts, &pt_n, x0, y_start, m_start, x0 + 512.0f, cur_y - 12.0f, 0.0f, 10, nseed, 14.0f);
            push_hermite_span(pts, &pt_n, x0 + 512.0f, cur_y - 12.0f, 0.0f, x1, cur_y, m_end, 10, nseed + 1u, 12.0f);
        }
        push_pt(pts, &pt_n, x1 + 48.0f, cur_y + 48.0f * m_end);
    }

    uint32_t col_i0 =
        (local_chunk == 0u && w->chunk_idx == 0u) ? 0u : (local_chunk * WORLD_CHUNK_CELLS + WORLD_CHUNK_PAD);
    uint32_t col_i1 = local_chunk * WORLD_CHUNK_CELLS + WORLD_CHUNK_PAD + WORLD_CHUNK_CELLS + WORLD_CHUNK_PAD;
    if (col_i1 >= w->cpu_nx)
        col_i1 = w->cpu_nx - 1u;
    world_sculpt_ground_range(w, col_i0, col_i1, pts, pt_n, 14.0f);

    /* Optional SDF structures (tubes / floating sky-islands / carved caverns) */
    if (enc == ENC_CAVERN_VAULT) {
        float y_ent        = y_start + 18.0f;
        float y_deep       = MU_MIN(y_ent + 420.0f, WORLD_H - 260.0f);
        float tunnel[5][3] = {{x0 + 130.0f, y_ent, 56.0f},
                              {x0 + 300.0f, y_ent + 195.0f, 54.0f},
                              {x0 + 520.0f, y_deep, 155.0f},
                              {x0 + 735.0f, y_deep - 95.0f, 92.0f},
                              {x0 + 890.0f, cur_y - 10.0f, 96.0f}};
        world_carve_tube_range(w, tunnel, 5, 22.0f, false);
    } else if (enc == ENC_BUTTERFLY_SKYWAY) {
        float iy1        = MU_MAX(world_height_at(w, x0 + 360.0f) - 210.0f, 640.0f);
        float iy2        = MU_MAX(iy1 - 115.0f, 520.0f);
        float isl1[3][3] = {{x0 + 250.0f, iy1, 24.0f}, {x0 + 350.0f, iy1 - 8.0f, 34.0f}, {x0 + 450.0f, iy1, 24.0f}};
        float isl2[3][3] = {{x0 + 600.0f, iy2, 24.0f}, {x0 + 700.0f, iy2 - 8.0f, 36.0f}, {x0 + 800.0f, iy2, 24.0f}};
        world_add_tube_range(w, isl1, 3, 18.0f);
        world_add_tube_range(w, isl2, 3, 18.0f);
    } else if (enc == ENC_DUAL_BRIDGE) {
        float by           = MU_MIN(y_start, cur_y) - 18.0f;
        float bridge[4][3] = {{x0 + 190.0f, by + 22.0f, 26.0f},
                              {x0 + 400.0f, by - 46.0f, 32.0f},
                              {x0 + 620.0f, by - 46.0f, 32.0f},
                              {x0 + 830.0f, by + 22.0f, 26.0f}};
        world_add_tube_range(w, bridge, 4, 20.0f);
    }

    /* Encounter Composition: meaningful player risk/reward & tactile mechanics */
    if (gchunk == 0u) {
        e->start_x = 460.0f;
        e->start_y = world_height_at(w, 460.0f) - 34.0f;
        add_decor(e, "waystone", 350.0f, world_height_at(w, 350.0f) + 4.0f, 0, -1, 0.98f, 0.1f, false, false);
        add_sign(e, w, "tilt", 630.0f, 0.0f, 1.0f);
        add_glim_ground(e, w, 690.0f, 940.0f, 6, 44.0f, true);
        add_seed(e, 955.0f, world_height_at(w, 955.0f) - 46.0f);
    } else if (enc == ENC_OPEN_CRUISE) {
        add_glim_ground(e, w, x0 + 140.0f, x0 + 840.0f, 8, 44.0f, true);
        add_seed(e, x0 + 500.0f, world_height_at(w, x0 + 500.0f) - 46.0f);
        if ((mu_pcg32_next_u32(&rng) % 2u) == 0u)
            add_bloom(e, w, FORM_PUFF, x0 + 210.0f, 0.0f);
        if (gchunk >= 2u && (mu_pcg32_next_u32(&rng) % 100u) < (uint32_t)(38.0f + diff * 36.0f)) {
            float px = x0 + 660.0f;
            add_prickle(e, w, px, 0.0f, 26.0f, (mu_pcg32_next_u32(&rng) % 2u) != 0u);
            add_glim_arc(e, px, world_height_at(w, px) - 62.0f, 105.0f, PI_F * 1.15f, PI_F * 1.85f, 5, diff > 0.35f);
        }
    } else if (enc == ENC_ELASTIC_SLALOM) {
        bool  gold    = (mu_pcg32_next_u32(&rng) % 2u) == 0u;
        bool  jellies = (biome == BIOME_REEF || biome == BIOME_BIOLUME || (mu_pcg32_next_u32(&rng) % 3u) == 0u);
        float c1 = x0 + 340.0f, c2 = x0 + 620.0f;
        add_cap_k(e, ph, w, c1, jellies ? world_height_at(w, c1) - 54.0f : 0.0f, 0.0f, 700.0f, jellies, gold,
                  jellies ? 18.0f : 0.0f);
        add_cap_k(e, ph, w, c2, jellies ? world_height_at(w, c2) - 78.0f : 0.0f, 0.0f, 730.0f, jellies, !gold,
                  jellies ? 22.0f : 0.0f);
        add_glim_arc(e, (c1 + c2) * 0.5f, world_height_at(w, c1) - 185.0f, 140.0f, PI_F * 1.05f, PI_F * 1.90f, 7, true);
        add_prickle(e, w, x0 + 480.0f, 0.0f, 27.0f, true);
        add_seed(e, x0 + 830.0f, world_height_at(w, x0 + 830.0f) - 46.0f);
    } else if (enc == ENC_CAVERN_VAULT) {
        float mid_x = x0 + 520.0f;
        float mid_y = world_floor_y(w, mid_x, y_start + 380.0f);
        add_decor(e, "ancient_arch", x0 + 210.0f, world_height_at(w, x0 + 210.0f) + 6.0f, 0, -1, 1.05f, 0.2f, false,
                  false);
        add_seed(e, mid_x - 85.0f, mid_y - 46.0f);
        add_secret_k(e, mid_x + 75.0f, mid_y - 16.0f, (mu_pcg32_next_u32(&rng) % 2u) ? 2u : 0u);
        add_bloom(e, w, (gchunk % 2u) ? FORM_EMBER : FORM_STONE, mid_x - 165.0f, mid_y + 4.0f);
        add_plug(e, ph, mid_x + 160.0f, mid_y - 32.0f, mid_y + 92.0f, 84.0f, 2);
        float wind_up[3][2] = {
            {x0 + 730.0f, mid_y - 40.0f}, {x0 + 800.0f, (mid_y + cur_y) * 0.5f}, {x0 + 875.0f, cur_y - 50.0f}};
        uint32_t wi = add_wind(ph, wind_up, 3, 122.0f, 440.0f, false, false);
        add_switch(e, mid_x - 10.0f, mid_y - 88.0f, 0u, wi); /* Chime unlocks full-swarm wind exit! */
        add_glim_ground(e, w, x0 + 360.0f, x0 + 680.0f, 6, 44.0f, true);
        for (float gx = mid_x - 150.0f; gx <= mid_x + 150.0f; gx += 105.0f) {
            float fy = world_floor_y(w, gx, y_start + 380.0f);
            add_decor(e, (biome == BIOME_CRYSTAL) ? "crystal_amethyst" : "glow_mushroom", gx, fy, 0, -1, 1.0f,
                      gx * 0.01f, false, false);
            float cy = world_ceil_y(w, gx + 30.0f, y_start + 380.0f);
            if (biome == BIOME_SPIRE || biome == BIOME_CRYSTAL)
                add_icicle(e, gx + 30.0f, cy - 8.0f, 82.0f);
            else
                add_decor(e, "hanging_vine", gx + 30.0f, cy, 0, 1, 0.9f, gx * 0.02f, false, true);
        }
    } else if (enc == ENC_LILY_CROSSING) {
        float    surf_y = y_start + 54.0f;
        float    flow   = (biome == BIOME_REEF) ? 145.0f : 95.0f;
        uint32_t pool   = add_water_flow(ph, x0 + 80.0f, x0 + 940.0f, surf_y, surf_y + 340.0f, flow);
        add_lily(e, ph, x0 + 310.0f, surf_y, 58.0f, pool);
        add_lily(e, ph, x0 + 500.0f, surf_y, 62.0f, pool);
        add_lily(e, ph, x0 + 690.0f, surf_y, 58.0f, pool);
        add_glim_arc(e, x0 + 500.0f, surf_y - 68.0f, 150.0f, PI_F * 1.1f, PI_F * 1.9f, 7, true);
        float bot_y = world_floor_y(w, x0 + 480.0f, surf_y + 120.0f);
        add_seed(e, x0 + 480.0f, bot_y - 44.0f);
        add_secret_k(e, x0 + 600.0f, bot_y - 26.0f, 0u);
        for (int f = 0; f < 4; f++) {
            add_critter(e, x0 + 280.0f + (float)f * 105.0f, surf_y + 85.0f + (float)(f % 2) * 45.0f, 75.0f, 0.40f,
                        (float)f * 1.4f, 0.92f, (uint8_t)(f % 4));
        }
    } else if (enc == ENC_TIDAL_LOCK) {
        float    surf_y = y_start + 52.0f;
        uint32_t pool   = add_water_flow(ph, x0 + 80.0f, x0 + 940.0f, surf_y, surf_y + 340.0f, 65.0f);
        float    mid_x  = x0 + 480.0f;
        float    bot_y  = world_floor_y(w, mid_x, surf_y + 120.0f);
        add_seed(e, mid_x - 110.0f, bot_y - 46.0f);
        add_prickle(e, w, mid_x + 55.0f, bot_y - 26.0f, 27.0f, false);
        add_cap_k(e, ph, w, x0 + 700.0f, surf_y + 42.0f, 0.0f, 690.0f, true, false, 18.0f);
        add_shell(e, mid_x - 35.0f, bot_y + 4.0f, pool, surf_y + 190.0f);
        add_glim_arc(e, x0 + 700.0f, surf_y - 48.0f, 110.0f, PI_F * 1.1f, PI_F * 1.85f, 6, true);
        add_plat(e, ph, x0 + 340.0f, surf_y - 36.0f, 260.0f, 0.0f, 52.0f, 1.3f, true);
    } else if (enc == ENC_CHIME_FERRY) {
        float    mid_y = y_start - 18.0f;
        uint32_t pid   = add_plat(e, ph, x0 + 280.0f, mid_y, 380.0f, -28.0f, 56.0f, 1.15f, false);
        add_cap_k(e, ph, w, x0 + 210.0f, 0.0f, 0.0f, 680.0f, false, true, 0.0f);
        add_switch(e, x0 + 250.0f, mid_y - 125.0f, 2u, pid); /* Bounce up to chime -> wakes ferry across chasm! */
        add_glim_arc(e, x0 + 500.0f, mid_y - 75.0f, 130.0f, PI_F * 1.1f, PI_F * 1.9f, 7, true);
        add_seed(e, x0 + 830.0f, world_height_at(w, x0 + 830.0f) - 46.0f);
    } else if (enc == ENC_GLACIER_LAUNCH) {
        if (ph->slick_count < MAX_SLICKS) {
            ph->slicks[ph->slick_count++] = (SlickZone){x0 + 130.0f, x0 + 880.0f, 680.0f, WORLD_H};
        }
        add_bloom(e, w, FORM_EMBER, x0 + 160.0f, 0.0f);
        add_glim_ground(e, w, x0 + 240.0f, x0 + 680.0f, 7, 42.0f, true);
        add_frozen(e, ph, x0 + 510.0f, world_height_at(w, x0 + 510.0f) - 42.0f);
        add_glim_arc(e, x0 + 890.0f, world_height_at(w, x0 + 860.0f) - 135.0f, 120.0f, PI_F * 1.05f, PI_F * 1.80f, 6,
                     true);
    } else if (enc == ENC_BRITTLE_DROP) {
        float rim_y = world_height_at(w, x0 + 200.0f);
        add_bloom(e, w, FORM_STONE, x0 + 165.0f, 0.0f);
        add_thin_ice(e, ph, x0 + 310.0f, x0 + 710.0f, rim_y + 10.0f, 2);
        add_glim_ground(e, w, x0 + 350.0f, x0 + 670.0f, 6, 44.0f, true);
        add_seed(e, x0 + 500.0f, rim_y + 285.0f);
        add_secret_k(e, x0 + 610.0f, rim_y + 285.0f, 1u); /* Shield Dew hidden beneath thin ice! */
    } else if (enc == ENC_BUTTERFLY_SKYWAY) {
        add_bloom(e, w, FORM_PUFF, x0 + 175.0f, 0.0f);
        add_cap_k(e, ph, w, x0 + 225.0f, 0.0f, 0.0f, 690.0f, false, true, 0.0f);
        float iy1 = MU_MAX(world_height_at(w, x0 + 350.0f), 500.0f);
        float iy2 = MU_MAX(world_height_at(w, x0 + 700.0f), 400.0f);
        add_critter(e, x0 + 520.0f, (iy1 + iy2) * 0.5f - 85.0f, 46.0f, 1.3f, 0.5f, 1.0f,
                    4u); /* Butterfly refills Flutter! */
        add_critter(e, x0 + 840.0f, iy2 - 80.0f, 42.0f, 1.4f, 2.2f, 0.95f, 5u);
        add_glim_ground(e, w, x0 + 280.0f, x0 + 420.0f, 4, 42.0f, true);
        add_secret_k(e, x0 + 700.0f, iy2 - 42.0f, 2u);
        add_glim_arc(e, x0 + 525.0f, (iy1 + iy2) * 0.5f - 70.0f, 95.0f, PI_F * 1.1f, PI_F * 1.9f, 5, true);
        add_seed(e, x0 + 840.0f, world_height_at(w, x0 + 840.0f) - 46.0f);
    } else if (enc == ENC_GALE_ASCENT) {
        float gx = x0 + 460.0f, gy = world_height_at(w, gx);
        float hy        = world_height_at(w, x0 + 720.0f);
        float gey[3][2] = {{gx, gy - 20.0f}, {gx + 95.0f, (gy + hy) * 0.5f}, {x0 + 710.0f, hy - 70.0f}};
        add_wind(ph, gey, 3, 130.0f, 520.0f, true, (biome == BIOME_REEF));
        add_decor(e, "wind_totem", gx - 68.0f, gy + 4.0f, 0, -1, 1.0f, 0.3f, false, false);
        add_cap_k(e, ph, w, gx - 35.0f, 0.0f, 0.10f, 700.0f, false, false, 0.0f);
        add_glim_arc(e, gx + 65.0f, (gy + hy) * 0.5f, 118.0f, PI_F * 0.9f, PI_F * 1.9f, 6, true);
        add_prickle(e, w, x0 + 290.0f, 0.0f, 26.0f, false);
        add_seed(e, x0 + 780.0f, world_height_at(w, x0 + 780.0f) - 46.0f);
    } else if (enc == ENC_DUAL_BRIDGE) {
        add_glim_ground(e, w, x0 + 340.0f, x0 + 680.0f, 5, 44.0f, true);
        add_seed(e, x0 + 510.0f, MU_MIN(y_start, cur_y) - 108.0f);
        add_glim_ground(e, w, x0 + 320.0f, x0 + 700.0f, 5, -90.0f, false);
        add_prickle(e, w, x0 + 510.0f, world_height_at(w, x0 + 510.0f) - 24.0f, 26.0f, false);
    } else { /* ENC_SHRINE_SANCTUM */
        uint32_t dist_m = (uint32_t)((w->total_origin_x + (double)(x0 + 512.0f) - 460.0) / 48.0);
        add_shrine(e, w, x0 + 512.0f, biome, dist_m);
        gs->shrine_count++;
        add_secret_k(e, x0 + 330.0f, world_height_at(w, x0 + 330.0f) - 48.0f, 1u); /* Shield Dew! */
        add_glim_ground(e, w, x0 + 220.0f, x0 + 820.0f, 9, 46.0f, true);
        add_seed(e, x0 + 720.0f, world_height_at(w, x0 + 720.0f) - 46.0f);
    }

    validate_chunk_encounters(e, w, x0, x1);
    scatter_chunk_flora(e, w, &rng, biome, x0, x1);
    uint32_t col_end = local_chunk * WORLD_CHUNK_CELLS + WORLD_CHUNK_PAD + WORLD_CHUNK_CELLS;
    if (col_end < w->cpu_nx)
        cur_y = w->heights[col_end];
    gs->cur_y     = cur_y;
    gs->end_slope = m_end;
}

static void prune_entities_before(Physics *ph, Entities *e, float min_x) {
    /* 1. Prune collider-owning entities and mark exactly which colliders stay alive */
    uint32_t dst = 0;
    for (uint32_t i = 0; i < e->cap_count; i++) {
        if (e->caps[i].x >= min_x && e->caps[i].col_idx < ph->collider_count) {
            e->caps[dst++] = e->caps[i];
        }
    }
    e->cap_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < e->plug_count; i++) {
        if (e->plugs[i].x >= min_x && e->plugs[i].col_idx < ph->collider_count) {
            e->plugs[dst++] = e->plugs[i];
        }
    }
    e->plug_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < e->frozen_count; i++) {
        if (!e->frozens[i].broken && e->frozens[i].x >= min_x && e->frozens[i].col_idx < ph->collider_count) {
            e->frozens[dst++] = e->frozens[i];
        }
    }
    e->frozen_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        if (!e->sheets[i].broken && e->sheets[i].x1 >= min_x && e->sheets[i].col_count > 0u &&
            e->sheets[i].col_start + e->sheets[i].col_count <= ph->collider_count) {
            e->sheets[dst++] = e->sheets[i];
        }
    }
    e->sheet_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < e->lily_count; i++) {
        if (e->lilies[i].active && e->lilies[i].x >= min_x && e->lilies[i].col_idx < ph->collider_count) {
            e->lilies[dst++] = e->lilies[i];
        }
    }
    e->lily_count = dst;

    dst = 0;
    uint32_t plat_remap[MAX_PLATS];
    for (uint32_t i = 0; i < MAX_PLATS; i++)
        plat_remap[i] = UINT32_MAX;
    for (uint32_t i = 0; i < e->plat_count; i++) {
        if (e->plats[i].x0 + fabsf(e->plats[i].dx) >= min_x && e->plats[i].col_idx < ph->collider_count) {
            plat_remap[i]   = dst;
            e->plats[dst++] = e->plats[i];
        }
    }
    e->plat_count = dst;

    /* Ownership bitmap prevents any surviving entity from holding UINT32_MAX or stale col_idx */
    bool col_keep[MAX_COLLIDERS] = {0};
    for (uint32_t i = 0; i < e->cap_count; i++)
        col_keep[e->caps[i].col_idx] = true;
    for (uint32_t i = 0; i < e->plug_count; i++)
        col_keep[e->plugs[i].col_idx] = true;
    for (uint32_t i = 0; i < e->frozen_count; i++)
        col_keep[e->frozens[i].col_idx] = true;
    for (uint32_t i = 0; i < e->lily_count; i++)
        col_keep[e->lilies[i].col_idx] = true;
    for (uint32_t i = 0; i < e->plat_count; i++)
        col_keep[e->plats[i].col_idx] = true;
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        for (uint32_t c = 0; c < e->sheets[i].col_count; c++) {
            col_keep[e->sheets[i].col_start + c] = true;
        }
    }

    uint32_t col_remap[MAX_COLLIDERS];
    for (uint32_t i = 0; i < MAX_COLLIDERS; i++)
        col_remap[i] = UINT32_MAX;
    uint32_t new_col = 0;
    for (uint32_t i = 0; i < ph->collider_count; i++) {
        if (col_keep[i]) {
            col_remap[i]             = new_col;
            ph->colliders[new_col++] = ph->colliders[i];
        }
    }
    ph->collider_count = new_col;
    for (uint32_t i = 0; i < e->cap_count; i++)
        e->caps[i].col_idx = col_remap[e->caps[i].col_idx];
    for (uint32_t i = 0; i < e->plug_count; i++)
        e->plugs[i].col_idx = col_remap[e->plugs[i].col_idx];
    for (uint32_t i = 0; i < e->frozen_count; i++)
        e->frozens[i].col_idx = col_remap[e->frozens[i].col_idx];
    for (uint32_t i = 0; i < e->sheet_count; i++)
        e->sheets[i].col_start = col_remap[e->sheets[i].col_start];
    for (uint32_t i = 0; i < e->lily_count; i++)
        e->lilies[i].col_idx = col_remap[e->lilies[i].col_idx];
    for (uint32_t i = 0; i < e->plat_count; i++)
        e->plats[i].col_idx = col_remap[e->plats[i].col_idx];

    // 2. Prune waters & remap shells / lilies
    uint32_t water_remap[MAX_WATERS];
    for (uint32_t i = 0; i < MAX_WATERS; i++)
        water_remap[i] = UINT32_MAX;
    uint32_t new_wat = 0;
    for (uint32_t i = 0; i < ph->water_count; i++) {
        if (ph->waters[i].x1 >= min_x) {
            water_remap[i]        = new_wat;
            ph->waters[new_wat++] = ph->waters[i];
        }
    }
    ph->water_count = new_wat;
    for (uint32_t i = 0; i < e->lily_count; i++) {
        e->lilies[i].pool_idx = (e->lilies[i].pool_idx < MAX_WATERS) ? water_remap[e->lilies[i].pool_idx] : UINT32_MAX;
    }
    dst = 0;
    for (uint32_t i = 0; i < e->shell_count; i++) {
        uint32_t np = (e->shells[i].pool_idx < MAX_WATERS) ? water_remap[e->shells[i].pool_idx] : UINT32_MAX;
        if (e->shells[i].x >= min_x && np != UINT32_MAX) {
            e->shells[dst]          = e->shells[i];
            e->shells[dst].pool_idx = np;
            dst++;
        }
    }
    e->shell_count = dst;

    // 3. Prune winds & remap switches
    uint32_t wind_remap[MAX_WINDS];
    for (uint32_t i = 0; i < MAX_WINDS; i++)
        wind_remap[i] = UINT32_MAX;
    dst = 0;
    for (uint32_t i = 0; i < ph->wind_count; i++) {
        if (ph->winds[i].pt_count > 0 && ph->winds[i].pts[ph->winds[i].pt_count - 1][0] >= min_x - 160.0f) {
            wind_remap[i]    = dst;
            ph->winds[dst++] = ph->winds[i];
        }
    }
    ph->wind_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < e->switch_count; i++) {
        if (e->switches[i].x < min_x)
            continue;
        uint32_t nt = e->switches[i].target_idx;
        if (e->switches[i].kind == 0u)
            nt = (nt < MAX_WINDS) ? wind_remap[nt] : UINT32_MAX;
        else if (e->switches[i].kind == 1u)
            nt = (nt < MAX_WATERS) ? water_remap[nt] : UINT32_MAX;
        else if (e->switches[i].kind == 2u)
            nt = (nt < MAX_PLATS) ? plat_remap[nt] : UINT32_MAX;
        e->switches[dst]            = e->switches[i];
        e->switches[dst].target_idx = nt;
        dst++;
    }
    e->switch_count = dst;

    dst = 0;
    for (uint32_t i = 0; i < ph->slick_count; i++) {
        if (ph->slicks[i].x1 >= min_x)
            ph->slicks[dst++] = ph->slicks[i];
    }
    ph->slick_count = dst;

// 4. Prune simple positioned arrays
#define PRUNE_ARR(arr, cnt, cond)                                                                                      \
    do {                                                                                                               \
        uint32_t _d = 0;                                                                                               \
        for (uint32_t _i = 0; _i < (cnt); _i++) {                                                                      \
            if (cond)                                                                                                  \
                (arr)[_d++] = (arr)[_i];                                                                               \
        }                                                                                                              \
        (cnt) = _d;                                                                                                    \
    } while (0)

    PRUNE_ARR(e->seeds, e->seed_count, e->seeds[_i].x >= min_x);
    PRUNE_ARR(e->glims, e->glim_count, e->glims[_i].x >= min_x);
    PRUNE_ARR(e->prickles, e->prickle_count, e->prickles[_i].x >= min_x);
    PRUNE_ARR(e->icicles, e->icicle_count, e->icicles[_i].x >= min_x);
    PRUNE_ARR(e->blooms, e->bloom_count, e->blooms[_i].x >= min_x);
    PRUNE_ARR(e->signs, e->sign_count, e->signs[_i].x >= min_x);
    PRUNE_ARR(e->secrets, e->secret_count, e->secrets[_i].x >= min_x);
    PRUNE_ARR(e->checks, e->check_count, e->checks[_i].x >= min_x);
    PRUNE_ARR(e->fish, e->fish_count, e->fish[_i].x >= min_x);
    PRUNE_ARR(e->decor, e->decor_count, e->decor[_i].x >= min_x);
    PRUNE_ARR(e->bg_items, e->bg_count, e->bg_items[_i].x >= min_x * e->bg_items[_i].depth - 640.0f);
#undef PRUNE_ARR
}

static void rebase_world_coords(World *w, Physics *ph, Entities *e, ParticlePool *pp, Blobs *bl, CamSpring *cam,
                                float *cam_x, float shift) {
    w->win_x0 -= shift;
    w->total_origin_x += (double)shift;
    *cam_x -= shift;
    if (cam)
        cam_spring_rebase(cam, shift);
    e->start_x -= shift;

    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        b->cx -= shift;
        b->pcx -= shift;
        for (int k = 0; k < b->n; k++) {
            b->px[k] -= shift;
            b->ox[k] -= shift;
        }
    }
    for (uint32_t i = 0; i < ph->collider_count; i++)
        ph->colliders[i].x -= shift;
    for (uint32_t i = 0; i < ph->wind_count; i++) {
        for (uint32_t k = 0; k < ph->winds[i].pt_count; k++)
            ph->winds[i].pts[k][0] -= shift;
    }
    for (uint32_t i = 0; i < ph->water_count; i++) {
        ph->waters[i].x0 -= shift;
        ph->waters[i].x1 -= shift;
    }
    for (uint32_t i = 0; i < ph->slick_count; i++) {
        ph->slicks[i].x0 -= shift;
        ph->slicks[i].x1 -= shift;
    }

    for (uint32_t i = 0; i < e->seed_count; i++)
        e->seeds[i].x -= shift;
    for (uint32_t i = 0; i < e->glim_count; i++)
        e->glims[i].x -= shift;
    for (uint32_t i = 0; i < e->cap_count; i++)
        e->caps[i].x -= shift;
    for (uint32_t i = 0; i < e->prickle_count; i++)
        e->prickles[i].x -= shift;
    for (uint32_t i = 0; i < e->shell_count; i++)
        e->shells[i].x -= shift;
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        e->sheets[i].x0 -= shift;
        e->sheets[i].x1 -= shift;
    }
    for (uint32_t i = 0; i < e->icicle_count; i++) {
        e->icicles[i].x -= shift;
        e->icicles[i].fx -= shift;
    }
    for (uint32_t i = 0; i < e->frozen_count; i++)
        e->frozens[i].x -= shift;
    for (uint32_t i = 0; i < e->bloom_count; i++)
        e->blooms[i].x -= shift;
    for (uint32_t i = 0; i < e->plug_count; i++)
        e->plugs[i].x -= shift;
    for (uint32_t i = 0; i < e->sign_count; i++)
        e->signs[i].x -= shift;
    for (uint32_t i = 0; i < e->secret_count; i++)
        e->secrets[i].x -= shift;
    for (uint32_t i = 0; i < e->check_count; i++)
        e->checks[i].x -= shift;
    for (uint32_t i = 0; i < e->fish_count; i++)
        e->fish[i].x -= shift;
    for (uint32_t i = 0; i < e->decor_count; i++)
        e->decor[i].x -= shift;
    for (uint32_t i = 0; i < e->lily_count; i++)
        e->lilies[i].x -= shift;
    for (uint32_t i = 0; i < e->plat_count; i++) {
        e->plats[i].x0 -= shift;
        e->plats[i].x -= shift;
    }
    for (uint32_t i = 0; i < e->switch_count; i++)
        e->switches[i].x -= shift;
    for (uint32_t i = 0; i < e->bg_count; i++)
        e->bg_items[i].x -= shift * e->bg_items[i].depth;

    for (uint32_t i = 0; i < pp->count; i++)
        pp->x[i] -= shift;
    for (uint32_t i = 0; i < bl->count; i++) {
        bl->states[i].tx -= shift;
        bl->states[i].ax -= shift;
    }
}

void journey_start(uint64_t seed, World *w, Physics *ph, Entities *e, WorldGenState *gs) {
    memset(e, 0, sizeof *e);
    e->combo  = 1;
    e->shield = 1;

    memset(gs, 0, sizeof *gs);
    gs->seed             = seed;
    gs->cur_y            = 1480.0f;
    gs->cur_biome        = BIOME_GLADE;
    gs->biome_rem        = 3u;
    gs->last_arch        = ENC_OPEN_CRUISE;
    gs->player_skill     = 0.55f;
    gs->tension          = 0.35f;
    gs->recent_biomes[0] = BIOME_GLADE;
    gs->recent_biomes[1] = BIOME_CANOPY;
    gs->recent_biomes[2] = BIOME_SANCTUARY;

    world_init_stream(w, seed);
    physics_init(ph, w);

    for (uint32_t c = 0; c < WORLD_CHUNKS; c++) {
        generate_local_chunk(w, ph, e, gs, c);
    }

    world_stamp_wake(w, e->start_x, e->start_y, 170.0f, 110.0f);
    physics_add(ph, 1, e->start_x, e->start_y, 0.0f, 0.0f, 1.0f);
    journey_eval_theme_at(w, gs, e->start_x, &w->theme);
}

void journey_stream_update(Gpu *g, World *w, Physics *ph, Entities *e, ParticlePool *pp, Blobs *bl, CamSpring *cam,
                           WorldGenState *gs, float *cam_x, float *cam_y) {
    (void)cam_y;
    const Body *lead    = physics_leader(ph);
    float       focus_x = lead ? MU_MAX(*cam_x, lead->cx) : *cam_x;
    bool        shifted = false;

    while (focus_x > w->win_x0 + 2250.0f) {
        world_shift_window(w);
        prune_entities_before(ph, e, w->win_x0 - 240.0f);
        generate_local_chunk(w, ph, e, gs, WORLD_CHUNKS - 1u);
        if (g)
            world_upload_chunk(g, w, WORLD_CHUNKS - 1u);
        shifted = true;
    }

    if (w->win_x0 >= WORLD_REBASE_X) {
        rebase_world_coords(w, ph, e, pp, bl, cam, cam_x, WORLD_REBASE_X);
    }
    if (shifted && g) {
        world_upload_pal(g, w);
        world_upload_wake(g, w, 0.0f, true);
    }
}

/* ============================================================
 * 9. SHARED SKY & MATH HELPERS
 * ============================================================ */
static float lerp_f(float a, float b, float t) { return a + (b - a) * t; }

static void eval_sky(const LevelTheme *th, float dawn, float out_top[3], float out_mid[3], float out_hor[3],
                     float out_sun[3], float out_hills[4][3]) {
    const SkyStop *A = dawn < 0.5f ? &th->sky_night : &th->sky_rise;
    const SkyStop *B = dawn < 0.5f ? &th->sky_rise : &th->sky_day;
    float          t = dawn < 0.5f ? dawn * 2.0f : (dawn - 0.5f) * 2.0f;
    t                = t * t * (3.0f - 2.0f * t);
    for (int c = 0; c < 3; c++) {
        out_top[c] = lerp_f(A->top[c], B->top[c], t);
        out_mid[c] = lerp_f(A->mid[c], B->mid[c], t);
        out_hor[c] = lerp_f(A->hor[c], B->hor[c], t);
        out_sun[c] = lerp_f(A->sun[c], B->sun[c], t);
        for (int h = 0; h < 4; h++)
            out_hills[h][c] = lerp_f(A->hills[h][c], B->hills[h][c], t);
    }
}

/* ============================================================
 * 10 / 11. PLATFORM ENTRY & RENDERER
 * ============================================================ */
#ifndef DAWN_MOBILE

#define FIXED_DT     (1.0f / 240.0f)
#define BLOOM_LEVELS 4
#define DESIGN_H     720.0f
#define MIN_VIEW_W   980.0f

typedef enum ScreenMode { MODE_TITLE = 0, MODE_PLAY, MODE_PAUSED, MODE_RESULTS } ScreenMode;

typedef struct App {
    Gpu          *g;
    Fg           *fg;
    Platform     *plat;
    Assets        as;
    World         world;
    WorldGenState gen;
    Physics       phys;
    Entities      ents;
    Blobs         blobs;
    ParticlePool  parts;

    Image   color_rt, bloom_rt, shot_rt;
    Sampler samp_lin, samp_near, samp_mir;

    Pipe pipe_sky, pipe_back, pipe_terrain, pipe_water;
    Pipe pipe_sprite, pipe_blob;
    Pipe pipe_prefilter, pipe_down, pipe_up, pipe_comp;

    DrawState st_opaque, st_premul, st_add;

    ScreenMode mode;
    BiomeId    last_biome;
    uint64_t   run_seed;
    uint32_t   dist_m, best_dist_m;
    int32_t    best_score;
    bool       asleep;
    float      dawn;
    float      dawn_boost;
    float      time;
    float      play_time;
    float      card_t;
    float      fixed_acc;

    FormKind  form;
    float     form_t;
    CamSpring cam;
    float     cam_x, cam_y, cam_zoom, cam_tilt;
    float     cam_shake;
    bool      prev_hop_down;

    uint32_t debug_vis;
    bool     autoplay;
    float    frame_ms[256];
    uint32_t frame_ms_n, frame_ms_idx;
    float    peak_vx, peak_spd, spd_sum;
    uint32_t spd_n;
} App;

static void ui_text(const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const char *txt, float x,
                    float y, float px_h, int align, float r, float g, float b, float a) {
    float scale   = px_h / fmaxf(as->font_size, 1.0f);
    float total_w = 0.0f;
    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < MAX_GLYPHS && as->glyphs[c].valid)
            total_w += as->glyphs[c].adv * scale;
    }
    float cx = x;
    if (align == 0)
        cx -= total_w * 0.5f;
    else if (align > 0)
        cx -= total_w;

    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c >= MAX_GLYPHS || !as->glyphs[c].valid)
            continue;
        const GlyphInfo *gi = &as->glyphs[c];
        if (*cnt < max_cnt && c != ' ') {
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = {cx + gi->bx * scale, y + gi->by * scale, gi->w * scale, gi->h * scale},
                .anchor_rot = {0.0f, 0.0f, 0.0f, 0.0f},
                .uv         = {gi->u0, gi->v0, gi->u1, gi->v1},
                .color      = {r, g, b, a},
                .fx         = {2.0f, 0.0f, 0.0f, (float)as->font_img.index},
            };
        }
        cx += gi->adv * scale;
    }
}

static void ui_text_id(Gpu *gpu, const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const char *txt,
                       float x, float y, float px_h, int align, float r, float g, float b, float a, bool shadow) {
    uint32_t ftex = image_sampled_id(gpu, as->font_img);
    if (shadow) {
        uint32_t before = *cnt;
        ui_text(as, out, cnt, max_cnt, txt, x + 2.0f, y + 2.5f, px_h, align, 0.05f, 0.02f, 0.10f, a * 0.65f);
        for (uint32_t i = before; i < *cnt; i++)
            out[i].fx[3] = (float)ftex;
    }
    uint32_t before = *cnt;
    ui_text(as, out, cnt, max_cnt, txt, x, y, px_h, align, r, g, b, a);
    for (uint32_t i = before; i < *cnt; i++)
        out[i].fx[3] = (float)ftex;
}

static void ui_sprite(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp, float x, float y,
                      float h_px, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp)
        return;
    float sc      = h_px / fmaxf(sp->h, 1.0f);
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = {x, y, sp->w * sc, sp->h * sc},
        .anchor_rot = {sp->ax, sp->ay, 0.0f, 0.0f},
        .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
        .color      = {r, g, b, a},
        .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
    };
}

static void start_journey(App *app, uint64_t seed, float initial_dawn) {
    if (app->world.wall) {
        gpu_wait_idle(app->g);
        world_free(app->g, &app->world);
    }
    app->run_seed = seed;
    journey_start(seed, &app->world, &app->phys, &app->ents, &app->gen);
    for (uint32_t c = 0; c < WORLD_CHUNKS; c++)
        world_upload_chunk(app->g, &app->world, c);
    world_upload_pal(app->g, &app->world);
    world_upload_wake(app->g, &app->world, 0.0f, true);

    blobs_init(&app->blobs);
    memset(&app->parts, 0, sizeof app->parts);
    mu_pcg32_init(&app->parts.rng, seed ^ 0x77112233ULL, 19u);

    app->cam_x     = app->ents.start_x + 110.0f;
    app->cam_y     = app->ents.start_y - 55.0f;
    app->cam_zoom  = 1.0f;
    app->cam_tilt  = 0.0f;
    app->cam_shake = 0.0f;
    cam_spring_init(&app->cam, app->cam_x, app->cam_y, 1.0f);
    app->asleep        = initial_dawn <= 0.01f;
    app->dawn          = initial_dawn;
    app->dawn_boost    = 0.0f;
    app->play_time     = 0.0f;
    app->dist_m        = 0u;
    app->card_t        = 3.2f;
    app->form          = FORM_NONE;
    app->form_t        = 0.0f;
    app->last_biome    = app->world.theme.id;
    app->prev_hop_down = false;
    if (initial_dawn > 0.2f) {
        world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 650.0f, 180.0f);
        world_upload_wake(app->g, &app->world, 0.0f, true);
    }
}

int main(int argc, char **argv) {
    uint32_t    width = 1280, height = 720, frame_limit = 0;
    const char *shot_path      = NULL;
    float       start_dawn     = 0.0f;
    float       override_cam_x = -1.0f;
    uint64_t    start_seed     = 0xDA001001ULL;
    bool        force_title    = false;
    bool        autoplay       = false;
    uint32_t    debug_vis      = 0u;
    int         validate       = 1;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc)
            shot_path = argv[++i];
        else if (!strcmp(argv[i], "--width") && i + 1 < argc)
            width = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--height") && i + 1 < argc)
            height = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc)
            frame_limit = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dawn") && i + 1 < argc)
            start_dawn = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--cam-x") && i + 1 < argc)
            override_cam_x = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--seed") && i + 1 < argc)
            start_seed = (uint64_t)strtoull(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--debug-vis") && i + 1 < argc)
            debug_vis = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--autoplay"))
            autoplay = true;
        else if (!strcmp(argv[i], "--title"))
            force_title = true;
        else if (!strcmp(argv[i], "--validate") && i + 1 < argc)
            validate = atoi(argv[++i]);
    }
    if (!frame_limit)
        frame_limit = shot_path ? 12u : (autoplay ? 1800u : UINT32_MAX);

    App *app       = calloc(1, sizeof *app);
    app->debug_vis = debug_vis;
    app->autoplay  = autoplay;
    app->g         = gpu_create(&(GpuDesc){
        .name              = "dawnlings",
        .width             = width,
        .height            = height,
        .enable_validation = validate != 0,
        .vsync             = !shot_path && !autoplay,
    });
    app->plat      = platform_create(&(PlatformDesc){
        .title    = "Dawnlings",
        .width    = width,
        .height   = height,
        .headless = (shot_path != NULL || autoplay),
    });
    if (!shot_path && !gpu_set_surface(app->g, platform_create_surface(app->plat, gpu_raw_instance(app->g)))) {
        fprintf(stderr, "dawnlings: failed to bind surface (%s)\n", gpu_error(app->g));
        return 1;
    }

    assets_load(app->g, &app->as);
    app->fg = fg_create(app->g);

    app->samp_lin  = sampler_linear_clamp(app->g);
    app->samp_near = sampler_nearest_clamp(app->g);
    app->samp_mir  = sampler_linear_repeat(app->g);

    app->color_rt = image_create(app->g, &(ImageDesc){
                                             .name   = "color",
                                             .format = FMT_RGBA16F,
                                             .usage  = IMG_ATTACH | IMG_SAMPLED | IMG_XFER_SRC,
                                         });
    app->bloom_rt = image_create(app->g, &(ImageDesc){
                                             .name        = "bloom",
                                             .frame_shift = 1,
                                             .mips        = BLOOM_LEVELS,
                                             .format      = FMT_RGBA16F,
                                             .usage       = IMG_ATTACH | IMG_SAMPLED,
                                         });
    app->shot_rt  = image_create(app->g, &(ImageDesc){
                                             .name   = "shot",
                                             .format = FMT_RGBA8_UNORM,
                                             .usage  = IMG_ATTACH | IMG_XFER_SRC,
                                         });

    ShaderId vs_scr =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "vs_screen", .stage = STAGE_VERTEX});
    ShaderId fs_sky =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_sky", .stage = STAGE_FRAGMENT});
    ShaderId fs_back =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_back", .stage = STAGE_FRAGMENT});
    ShaderId fs_terr = shader_load(
        app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_terrain", .stage = STAGE_FRAGMENT});
    ShaderId fs_wat =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_water", .stage = STAGE_FRAGMENT});
    ShaderId vs_spr =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "vs_sprite", .stage = STAGE_VERTEX});
    ShaderId fs_spr =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_sprite", .stage = STAGE_FRAGMENT});
    ShaderId vs_blb =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "vs_blob", .stage = STAGE_VERTEX});
    ShaderId fs_blb =
        shader_load(app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_blob", .stage = STAGE_FRAGMENT});
    ShaderId fs_pre = shader_load(
        app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_bloom_prefilter", .stage = STAGE_FRAGMENT});
    ShaderId fs_down = shader_load(
        app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_bloom_down", .stage = STAGE_FRAGMENT});
    ShaderId fs_up = shader_load(
        app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_bloom_up", .stage = STAGE_FRAGMENT});
    ShaderId fs_comp = shader_load(
        app->g, &(ShaderDesc){.path = "shaders/dawn.slang", .entry = "fs_composite", .stage = STAGE_FRAGMENT});

    app->pipe_sky       = pipe_graphics(app->g, vs_scr, fs_sky);
    app->pipe_back      = pipe_graphics(app->g, vs_scr, fs_back);
    app->pipe_terrain   = pipe_graphics(app->g, vs_scr, fs_terr);
    app->pipe_water     = pipe_graphics(app->g, vs_scr, fs_wat);
    app->pipe_sprite    = pipe_graphics(app->g, vs_spr, fs_spr);
    app->pipe_blob      = pipe_graphics(app->g, vs_blb, fs_blb);
    app->pipe_prefilter = pipe_graphics(app->g, vs_scr, fs_pre);
    app->pipe_down      = pipe_graphics(app->g, vs_scr, fs_down);
    app->pipe_up        = pipe_graphics(app->g, vs_scr, fs_up);
    app->pipe_comp      = pipe_graphics(app->g, vs_scr, fs_comp);

    app->st_opaque               = draw_state_opaque(SC_1, CULL_NONE);
    app->st_opaque.depth_compare = CMP_NONE;
    app->st_opaque.depth_write   = 0;
    app->st_premul               = app->st_opaque;
    app->st_premul.blend         = BLEND_PREMUL;
    app->st_add                  = app->st_opaque;
    app->st_add.blend            = BLEND_ADD;

    start_journey(app, start_seed, start_dawn);
    if (override_cam_x > 0.0f) {
        while ((float)(app->world.total_origin_x + (double)app->cam_x) + 1024.0f < override_cam_x) {
            app->cam_x += 1024.0f;
            float cy_tmp         = world_height_at(&app->world, app->cam_x) - 34.0f;
            app->phys.body_count = 0;
            physics_add(&app->phys, 1, app->cam_x, cy_tmp, 0.0f, 0.0f, 1.0f);
            journey_stream_update(app->g, &app->world, &app->phys, &app->ents, &app->parts, &app->blobs, &app->cam,
                                  &app->gen, &app->cam_x, &app->cam_y);
        }
        float local_x        = (float)((double)override_cam_x - app->world.total_origin_x);
        float cy             = world_height_at(&app->world, local_x) - 34.0f;
        app->phys.body_count = 0;
        physics_add(&app->phys, 1, local_x, cy, 0.0f, 0.0f, 1.0f);
        world_stamp_wake(&app->world, local_x, cy, 360.0f, 150.0f);
        world_upload_wake(app->g, &app->world, 0.0f, true);
        journey_eval_theme_at(&app->world, &app->gen, local_x, &app->world.theme);
        app->last_biome = app->world.theme.id;
        app->dist_m     = override_cam_x > 500.0f ? (uint32_t)((override_cam_x - 500.0f) / 48.0f) : 0u;
        app->cam_x      = local_x;
        app->cam_y      = cy - 40.0f;
        cam_spring_init(&app->cam, app->cam_x, app->cam_y, 1.0f);
        app->asleep = false;
    }
    app->mode = ((shot_path || autoplay) && !force_title) ? MODE_PLAY : MODE_TITLE;
    if ((shot_path || autoplay) && start_dawn > 0.0f && !force_title)
        app->asleep = false;
    if (autoplay && app->asleep) {
        app->asleep = false;
        app->dawn   = fmaxf(app->dawn, 0.45f);
        world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 320.0f, 140.0f);
    }

    const MuInputState *inp         = platform_input(app->plat);
    uint8_t            *shot_pixels = NULL;
    uint32_t            frame       = 0;

    while (frame < frame_limit && platform_poll(app->plat)) {
        uint64_t t_start_ns = mu_clock_ns();
        if (mu_input_key_pressed(inp, MU_KEY_F3)) {
            app->debug_vis = (app->debug_vis + 1u) % 3u;
        }
        if (mu_input_key_pressed(inp, MU_KEY_ESCAPE)) {
            if (app->mode == MODE_PLAY)
                app->mode = MODE_PAUSED;
            else if (app->mode == MODE_PAUSED)
                app->mode = MODE_PLAY;
            else if (app->mode == MODE_TITLE)
                break;
            else
                app->mode = MODE_TITLE;
        }

        if (app->mode == MODE_TITLE &&
            (mu_input_key_pressed(inp, MU_KEY_SPACE) || mu_input_key_pressed(inp, MU_KEY_ENTER) ||
             mu_input_mouse_pressed(inp, MU_MOUSE_LEFT))) {
            app->mode   = MODE_PLAY;
            app->card_t = 3.0f;
        }
        if (mu_input_key_pressed(inp, MU_KEY_R)) {
            start_journey(app, app->run_seed + 1337ULL, 0.0f);
            app->mode = MODE_PLAY;
        }
        if (app->mode == MODE_RESULTS &&
            (autoplay || mu_input_key_pressed(inp, MU_KEY_SPACE) || mu_input_key_pressed(inp, MU_KEY_ENTER) ||
             mu_input_mouse_pressed(inp, MU_MOUSE_LEFT))) {
            start_journey(app, app->run_seed + 9173ULL, autoplay ? 0.55f : 0.0f);
            app->mode = MODE_PLAY;
            if (autoplay)
                app->asleep = false;
        }

        float dt = (shot_path || autoplay) ? (1.0f / 60.0f) : MU_CLAMP(inp->dt, 0.0f, 0.05f);
        app->time += dt;
        if (app->card_t > 0.0f)
            app->card_t = fmaxf(0.0f, app->card_t - dt);

        if (app->mode == MODE_PLAY) {
            float tilt_in   = (float)mu_input_key_down(inp, MU_KEY_RIGHT) + (float)mu_input_key_down(inp, MU_KEY_D) -
                              (float)mu_input_key_down(inp, MU_KEY_LEFT) - (float)mu_input_key_down(inp, MU_KEY_A);
            bool  jump_down = mu_input_key_down(inp, MU_KEY_SPACE);
            bool  split_pr  = mu_input_key_pressed(inp, MU_KEY_DOWN) || mu_input_key_pressed(inp, MU_KEY_S);
            bool  gather_dn = mu_input_key_down(inp, MU_KEY_UP) || mu_input_key_down(inp, MU_KEY_W);

            if (autoplay) {
                const Body *lb = physics_leader(&app->phys);
                tilt_in        = 1.0f;
                /* Smart obstacle hop + air flutter cadence across unknown procedural terrain */
                bool hill_ahead   = lb && (world_height_at(&app->world, lb->cx + 115.0f) < lb->cy - 18.0f);
                bool periodic_hop = ((frame % 52u) < 16u);
                jump_down         = hill_ahead || periodic_hop;
                if (lb && lb->air > 0.28f && lb->vy_avg > 180.0f && (frame % 90u) == 0u)
                    split_pr = true;
            }
            bool jump_edge     = jump_down && !app->prev_hop_down;
            app->prev_hop_down = jump_down;

            if (app->asleep && (fabsf(tilt_in) > 0.01f || jump_down)) {
                app->asleep = false;
                world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 260.0f, 110.0f);
            }

            if (split_pr) {
                const Body *lb = physics_leader(&app->phys);
                if (lb && lb->air > 0.08f && lb->count == 1) {
                    physics_dive(&app->phys);
                } else {
                    physics_split_all(&app->phys);
                    if (!app->phys.ev_split)
                        physics_dive(&app->phys);
                }
            }
            if (jump_edge) {
                if (physics_press_hop(&app->phys) && app->phys.ev_fluttered) {
                    Body *lb = physics_leader(&app->phys);
                    if (lb)
                        particles_spawn(&app->parts, lb->cx, lb->cy, 0, 0, 90.0f, 0.38f, 0.72f, 0.96f, 1.0f, 0.85f, 3);
                }
            }
            app->phys.gather = gather_dn;

            app->fixed_acc += dt;
            while (app->fixed_acc >= FIXED_DT) {
                float target_tilt = tilt_in * 0.46f;
                float ta          = -2.0f * 14.0f * app->phys.tilt_v - 196.0f * (app->phys.tilt - target_tilt);
                app->phys.tilt_v += ta * FIXED_DT;
                app->phys.tilt += app->phys.tilt_v * FIXED_DT;

                physics_hold_hop(&app->phys, FIXED_DT, jump_down);
                physics_step(&app->phys, FIXED_DT);
                entities_step_fixed(&app->ents, &app->phys, FIXED_DT, app->phys.time);
                cam_spring_step(&app->cam, &app->phys, &app->world, FIXED_DT, 1.0f);
                app->fixed_acc -= FIXED_DT;
            }
            if (app->phys.ev_landed) {
                const Body *lb = physics_leader(&app->phys);
                if (lb && app->phys.ev_land_speed > 280.0f) {
                    for (int p = 0; p < 6; p++) {
                        float vx = ((float)(p % 3) - 1.0f) * 110.0f + lb->vx_avg * 0.25f;
                        particles_spawn(&app->parts, lb->cx, lb->cy + lb->R * 0.75f, vx,
                                        -85.0f - (float)(p % 2) * 45.0f, 13.0f, 0.42f, 0.98f, 0.94f, 0.84f, 0.75f, 0);
                    }
                }
            }
            app->phys.ev_jumped = app->phys.ev_fluttered = app->phys.ev_split = false;
            app->phys.ev_merged = app->phys.ev_landed = false;

            if (app->form != FORM_NONE) {
                app->form_t -= dt;
                if (app->form_t <= 0.0f) {
                    app->form   = FORM_NONE;
                    app->form_t = 0.0f;
                }
            }
            app->phys.form  = app->form;
            app->phys.morph = MU_CLAMP(app->phys.morph + dt * (app->form != FORM_NONE ? 7.0f : -5.0f), 0.0f, 1.0f);

            entities_step(&app->ents, &app->world, &app->phys, &app->parts, dt, app->time, &app->form, &app->form_t,
                          &app->cam_shake, &app->dawn_boost);

            if (app->ents.game_over) {
                if (app->dist_m > app->best_dist_m)
                    app->best_dist_m = app->dist_m;
                if (app->ents.score > app->best_score)
                    app->best_score = app->ents.score;
                app->mode = MODE_RESULTS;
            } else {
                app->play_time += dt;
            }

            Body *lead = physics_leader(&app->phys);
            if (lead) {
                double   abs_x = app->world.total_origin_x + (double)lead->cx;
                uint32_t d     = abs_x > 500.0 ? (uint32_t)((abs_x - 500.0) / 48.0) : 0u;
                if (d > app->dist_m)
                    app->dist_m = d;

                float spd = hypotf(lead->vx_avg, lead->vy_avg);
                if (fabsf(lead->vx_avg) > app->peak_vx)
                    app->peak_vx = fabsf(lead->vx_avg);
                if (spd > app->peak_spd)
                    app->peak_spd = spd;
                app->spd_sum += fabsf(lead->vx_avg);
                app->spd_n++;

                world_stamp_wake(&app->world, lead->cx, lead->cy, 155.0f + lead->R * 1.4f, 95.0f);

                float cyc       = 0.52f + 0.36f * sinf(app->play_time * 0.09f - 0.8f);
                float want_dawn = MU_CLAMP(cyc + app->dawn_boost + (float)app->ents.combo * 0.03f, 0.14f, 0.98f);
                if (!app->asleep)
                    app->dawn += (want_dawn - app->dawn) * (1.0f - expf(-1.2f * dt));
            }
            app->cam_x      = app->cam.x;
            app->cam_y      = app->cam.y;
            app->cam_zoom   = app->cam.zoom;
            app->cam_tilt   = app->cam.tilt;
            app->cam_shake  = fmaxf(0.0f, app->cam_shake - dt * 2.2f);
            app->dawn_boost = fmaxf(0.0f, app->dawn_boost - dt * 0.04f);

            journey_stream_update(app->g, &app->world, &app->phys, &app->ents, &app->parts, &app->blobs, &app->cam,
                                  &app->gen, &app->cam_x, &app->cam_y);
            journey_eval_theme_at(&app->world, &app->gen, app->cam_x, &app->world.theme);
            if (app->world.theme.id != app->last_biome) {
                app->last_biome = app->world.theme.id;
                app->card_t     = 3.0f;
            }
        }

        uint32_t ww = 0, wh = 0;
        platform_size(app->plat, &ww, &wh);
        gpu_resize(app->g, ww, wh);
        if (!frame_begin(app->g)) {
            mu_sleep_ms(16);
            continue;
        }

        GpuInfo info = gpu_info(app->g);
        world_upload_wake(app->g, &app->world, dt, false);

        float base_scale = fminf((float)info.height / DESIGN_H, (float)info.width / MIN_VIEW_W);
        float scale      = base_scale * app->cam_zoom;
        float view_w     = (float)info.width / scale;
        float view_h     = (float)info.height / scale;

        Range      fd_rng = arena_alloc(app->g, ARENA_TRANSIENT, sizeof(FrameData), 16);
        Range      sp_rng = arena_alloc(app->g, ARENA_TRANSIENT, MAX_SPRITES * sizeof(SpriteRec), 16);
        Range      bl_rng = arena_alloc(app->g, ARENA_TRANSIENT, MAX_BLOB_VERTS * sizeof(BlobVert), 16);
        FrameData *fd     = (FrameData *)((uint8_t *)buffer_info(app->g, fd_rng.buffer).mapped + fd_rng.offset);
        SpriteRec *sp     = (SpriteRec *)((uint8_t *)buffer_info(app->g, sp_rng.buffer).mapped + sp_rng.offset);
        BlobVert  *bv     = (BlobVert *)((uint8_t *)buffer_info(app->g, bl_rng.buffer).mapped + bl_rng.offset);

        memset(fd, 0, sizeof *fd);
        float shake      = app->cam_shake * app->cam_shake * 14.0f;
        fd->cam[0]       = app->cam_x + sinf(app->time * 51.0f) * shake;
        fd->cam[1]       = app->cam_y + cosf(app->time * 43.0f) * shake;
        fd->cam[2]       = scale;
        fd->cam[3]       = app->cam_tilt;
        fd->view[0]      = (float)info.width;
        fd->view[1]      = (float)info.height;
        fd->view[2]      = base_scale;
        fd->view[3]      = 1480.0f;
        fd->state[0]     = app->time;
        fd->state[1]     = app->dawn;
        fd->state[2]     = app->world.theme.aurora;
        fd->state[3]     = app->cam_zoom;
        fd->world_dim[0] = app->world.win_x0;
        fd->world_dim[1] = app->world.W;
        fd->world_dim[2] = app->world.cell;
        fd->world_dim[3] = 1.0f;
        fd->grid_dim[0]  = (float)WORLD_TEX_NX;
        fd->grid_dim[1]  = (float)app->world.ny;
        fd->grid_dim[2]  = 1.0f / scale;
        fd->grid_dim[3]  = 1.0f / base_scale;

        float k  = MU_CLAMP(app->dawn / 0.7f, 0.0f, 1.0f);
        float kt = k * k * (3.0f - 2.0f * k);
        for (int c = 0; c < 3; c++)
            fd->tint_night[c] = lerp_f(app->world.theme.night_tint[c], 1.0f, kt);
        fd->tint_night[3] = 0.032f;
        memcpy(fd->style, app->world.theme.style, sizeof fd->style);

        float hills_rgb[4][3];
        eval_sky(&app->world.theme, app->dawn, fd->sky_top, fd->sky_mid, fd->sky_hor, fd->sky_sun, hills_rgb);
        for (int h = 0; h < 4; h++) {
            fd->hills_base[h][0] = app->world.theme.hills_base[h];
            fd->hills_base[h][1] = app->world.theme.hills_amp[h];
            fd->hills_base[h][2] = app->world.theme.hills_par[h];
            memcpy(fd->hills_f[h], app->world.theme.hills_f[h], 16);
            memcpy(fd->hills_col[h], hills_rgb[h], 12);
            memcpy(fd->dusk[h], app->world.theme.dusk[h], 12);
        }
        fd->hills_base[0][3] = (float)app->world.total_origin_x;
        for (int c = 0; c < 3; c++)
            memcpy(fd->water_col[c], app->world.theme.water_col[c], 12);
        uint32_t wc = 0;
        for (uint32_t wi = 0; wi < app->phys.water_count && wc < 8u; wi++) {
            if (app->phys.waters[wi].x1 < app->cam_x - view_w || app->phys.waters[wi].x0 > app->cam_x + view_w)
                continue;
            fd->waters[wc][0] = app->phys.waters[wi].x0;
            fd->waters[wc][1] = app->phys.waters[wi].x1;
            fd->waters[wc][2] = app->phys.waters[wi].y;
            fd->waters[wc][3] = app->phys.waters[wi].y1;
            wc++;
        }
        fd->water_count  = wc;
        uint32_t s0      = (uint32_t)((app->world.chunk_idx + 0u) % WORLD_CHUNKS);
        uint32_t s1      = (uint32_t)((app->world.chunk_idx + 1u) % WORLD_CHUNKS);
        uint32_t s2      = (uint32_t)((app->world.chunk_idx + 2u) % WORLD_CHUNKS);
        uint32_t s3      = (uint32_t)((app->world.chunk_idx + 3u) % WORLD_CHUNKS);
        fd->sdf_id0      = image_sampled_id(app->g, app->world.sdf_chunks[s0]);
        fd->sdf_id1      = image_sampled_id(app->g, app->world.sdf_chunks[s1]);
        fd->sdf_id2      = image_sampled_id(app->g, app->world.sdf_chunks[s2]);
        fd->sdf_id3      = image_sampled_id(app->g, app->world.sdf_chunks[s3]);
        fd->wake_id      = image_sampled_id(app->g, app->world.wake_tex);
        fd->pal_id       = image_sampled_id(app->g, app->world.pal_tex);
        fd->paper_id     = image_sampled_id(app->g, app->as.paper_img);
        fd->marks_id     = image_sampled_id(app->g, app->as.marks_img);
        fd->atlas_id     = image_sampled_id(app->g, app->as.atlas_img);
        fd->linear_samp  = sampler_id(app->g, app->samp_lin);
        fd->nearest_samp = sampler_id(app->g, app->samp_near);
        fd->mirror_samp  = sampler_id(app->g, app->samp_mir);
        fd->pad1         = (app->debug_vis == 1u) ? 1u : 0u;

        uint64_t fd_addr = buffer_info(app->g, fd_rng.buffer).address + fd_rng.offset;
        uint64_t sp_addr = buffer_info(app->g, sp_rng.buffer).address + sp_rng.offset;
        uint64_t bv_addr = buffer_info(app->g, bl_rng.buffer).address + bl_rng.offset;

        uint32_t bv_cnt = 0, face_cnt = 0;
        uint32_t sp_bg0 = 0, sp_bg1 = 0, sp_play0 = 0, sp_play1 = 0, sp_fg0 = 0, sp_fg1 = 0, sp_ui0 = 0, sp_ui1 = 0;

        sp_bg0 = 0;
        sp_bg1 = 0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 0, sp,
                            &sp_bg1, MAX_SPRITES);

        sp_play0 = sp_bg1;
        sp_play1 = sp_play0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 1, sp,
                            &sp_play1, MAX_SPRITES);
        float gx = 1500.0f * sinf(app->phys.tilt), gy = 1500.0f * cosf(app->phys.tilt);
        particles_step_and_draw(&app->parts, &app->as, app->mode == MODE_PLAY ? dt : 0.0f, gx, gy, sp, &sp_play1,
                                MAX_SPRITES);

        float alpha = app->fixed_acc / FIXED_DT;
        blobs_update_and_build(&app->blobs, &app->phys, &app->world, &app->as, alpha,
                               app->mode == MODE_PLAY ? dt : 0.0f, app->time, app->form_t, app->asleep, bv, &bv_cnt,
                               MAX_BLOB_VERTS, sp + sp_play1, &face_cnt, MAX_SPRITES - sp_play1);

        sp_fg0 = sp_play1 + face_cnt;
        sp_fg1 = sp_fg0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 2, sp,
                            &sp_fg1, MAX_SPRITES);

        sp_ui0     = sp_fg1;
        sp_ui1     = sp_ui0;
        float ui_h = (float)info.height, ui_w = (float)info.width;
        float sc_ui = MU_CLAMP(ui_h / 720.0f, 0.65f, 1.8f);
        char  hud[128];

        if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_distance"), 40.0f * sc_ui, 38.0f * sc_ui,
                      26.0f * sc_ui, 1, 1, 1, 0.95f);
            snprintf(hud, sizeof hud, "%um", app->dist_m);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 64.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1,
                       0.98f, 0.95f, 0.86f, 0.95f, true);

            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_seed"), 166.0f * sc_ui, 38.0f * sc_ui,
                      24.0f * sc_ui, 1, 1, 1, 0.95f);
            snprintf(hud, sizeof hud, "%d", app->ents.got_seeds);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 188.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui,
                       -1, 1.0f, 0.92f, 0.72f, 0.95f, true);

            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_glimmer"), 256.0f * sc_ui, 38.0f * sc_ui,
                      24.0f * sc_ui, 1, 1, 1, 0.95f);
            snprintf(hud, sizeof hud, "%d", app->ents.got_glims);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 278.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui,
                       -1, 0.80f, 0.97f, 0.95f, 0.95f, true);

            if (app->ents.combo > 1) {
                snprintf(hud, sizeof hud, "Score %d   (x%d)", app->ents.score, app->ents.combo);
            } else {
                snprintf(hud, sizeof hud, "Score %d", app->ents.score);
            }
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, ui_w * 0.5f, 24.0f * sc_ui, 22.0f * sc_ui, 0,
                       0.98f, 0.94f, 0.82f, 0.95f, true);

            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_shield"), ui_w - 40.0f * sc_ui,
                      38.0f * sc_ui, 26.0f * sc_ui, app->ents.shield ? 0.65f : 0.5f, app->ents.shield ? 0.98f : 0.5f,
                      1.0f, app->ents.shield ? 0.95f : 0.35f);

            if (app->debug_vis > 0u) {
                float p50 = 0, p95 = 0, p99 = 0;
                mu_stats_window_pcts(app->frame_ms, app->frame_ms_n, &p50, &p95, &p99);
                const Body              *lb      = physics_leader(&app->phys);
                static const char *const MS_N[7] = {"GND", "ROLL", "AIR", "BNCE", "GLDE", "DIVE", "WATR"};
                const char              *ms      = (lb && (uint32_t)lb->move_state < 7u) ? MS_N[lb->move_state] : "?";
                snprintf(hud, sizeof hud, "%ux%u 1:1 | %s v=(%.0f,%.0f) | E%u T%.2f | P50 %.2f P95 %.2f P99 %.2fms%s",
                         info.width, info.height, ms, lb ? lb->vx_avg : 0.0f, lb ? lb->vy_avg : 0.0f,
                         app->gen.active_enc, app->gen.tension, p50, p95, p99, app->debug_vis == 1u ? " | MIP" : "");
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 16.0f * sc_ui, 56.0f * sc_ui, 15.0f * sc_ui,
                           -1, 0.85f, 0.98f, 0.92f, 0.94f, true);
            }

            if (app->ents.toast_t > 0.0f) {
                float fade = MU_CLAMP(app->ents.toast_t, 0.0f, 1.0f);
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->ents.toast, ui_w * 0.5f, 84.0f * sc_ui,
                           28.0f * sc_ui, 0, 1.0f, 0.92f, 0.68f, fade, true);
            } else if (app->card_t > 0.0f) {
                float fade = MU_CLAMP(app->card_t, 0.0f, 1.0f);
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->world.theme.name, ui_w * 0.5f,
                           84.0f * sc_ui, 40.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, fade, true);
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->world.theme.subtitle, ui_w * 0.5f,
                           130.0f * sc_ui, 20.0f * sc_ui, 0, 0.88f, 0.84f, 0.96f, fade * 0.85f, true);
            }
            if (app->asleep) {
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES,
                           "A/D Tilt   |   Space Hop + Mid-Air Flutter   |   S Split   |   W Gather", ui_w * 0.5f,
                           ui_h - 48.0f * sc_ui, 20.0f * sc_ui, 0, 0.95f, 0.92f, 0.88f, 0.85f, true);
            }
        } else if (app->mode == MODE_TITLE) {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "DAWNLINGS", ui_w * 0.5f, ui_h * 0.28f,
                       78.0f * sc_ui, 0, 1.0f, 0.95f, 0.84f, 0.98f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Endless Nocturne Journey", ui_w * 0.5f,
                       ui_h * 0.42f, 28.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.92f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Press SPACE or Click to Awaken", ui_w * 0.5f,
                       ui_h * 0.54f, 24.0f * sc_ui, 0, 1.0f, 0.86f, 0.58f, 0.80f + 0.2f * sinf(app->time * 3.5f), true);
        } else if (app->mode == MODE_PAUSED) {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "PAUSED", ui_w * 0.5f, ui_h * 0.40f, 54.0f * sc_ui,
                       0, 1.0f, 0.96f, 0.88f, 0.98f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "ESC Resume   |   R New Procedural Journey",
                       ui_w * 0.5f, ui_h * 0.52f, 22.0f * sc_ui, 0, 0.88f, 0.90f, 0.98f, 0.90f, true);
        } else {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "LANTERN EXTINGUISHED", ui_w * 0.5f, ui_h * 0.34f,
                       54.0f * sc_ui, 0, 1.0f, 0.90f, 0.72f, 0.98f, true);
            snprintf(hud, sizeof hud, "Distance %um   |   Score %d   |   Best %um", app->dist_m, app->ents.score,
                     app->best_dist_m);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.48f, 24.0f * sc_ui, 0,
                       0.98f, 0.96f, 0.92f, 0.95f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Press SPACE or R for New Endless Journey",
                       ui_w * 0.5f, ui_h * 0.60f, 22.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.90f, true);
        }

        DrawPush dp = {.fd_addr = fd_addr, .sprites_addr = sp_addr, .blobs_addr = bv_addr};
        fg_begin(app->fg);
        FgImage fg_col   = fg_import(app->fg, app->color_rt);
        FgImage fg_bloom = fg_import(app->fg, app->bloom_rt);
        FgImage fg_paper = fg_import(app->fg, app->as.paper_img);
        FgImage fg_marks = fg_import(app->fg, app->as.marks_img);
        FgImage fg_atlas = fg_import(app->fg, app->as.atlas_img);
        FgImage fg_font  = fg_import(app->fg, app->as.font_img);
        FgImage fg_pal   = fg_import(app->fg, app->world.pal_tex);
        FgImage fg_wake  = fg_import(app->fg, app->world.wake_tex);
        FgImage fg_sdf0  = fg_import(app->fg, app->world.sdf_chunks[s0]);
        FgImage fg_sdf1  = fg_import(app->fg, app->world.sdf_chunks[s1]);
        FgImage fg_sdf2  = fg_import(app->fg, app->world.sdf_chunks[s2]);
        FgImage fg_sdf3  = fg_import(app->fg, app->world.sdf_chunks[s3]);

        // Pass 1: Scene render target (sky, cavern backdrop, sprites, blobs, terrain, glow sprites)
        FG_PASS(app->fg, p, .name = "scene", .pipe = app->pipe_sky, .state = app->st_opaque,
                .colors = {rt_write(fg_col)},
                .images = {tex(fg_sdf0), tex(fg_sdf1), tex(fg_sdf2), tex(fg_sdf3), tex(fg_pal), tex(fg_wake),
                           tex(fg_paper), tex(fg_marks), tex(fg_atlas)}) {
            draw_push(p, dp, 3, 1);

            bind_pipe(p, app->pipe_back);
            set_state(p, app->st_premul);
            draw_push(p, dp, 3, 1);

            if (sp_bg1 > sp_bg0) {
                DrawPush dp_bg     = dp;
                dp_bg.sprites_addr = sp_addr + (uint64_t)sp_bg0 * sizeof(SpriteRec);
                dp_bg.extra[0]     = 0.55f;
                bind_pipe(p, app->pipe_sprite);
                set_state(p, app->st_premul);
                draw_push(p, dp_bg, 6, sp_bg1 - sp_bg0);
            }

            if (sp_play1 > sp_play0) {
                DrawPush dp_pl     = dp;
                dp_pl.sprites_addr = sp_addr + (uint64_t)sp_play0 * sizeof(SpriteRec);
                dp_pl.extra[0]     = 1.0f;
                bind_pipe(p, app->pipe_sprite);
                set_state(p, app->st_premul);
                draw_push(p, dp_pl, 6, sp_play1 - sp_play0);
            }

            if (bv_cnt > 0) {
                bind_pipe(p, app->pipe_blob);
                set_state(p, app->st_premul);
                draw_push(p, dp, bv_cnt, 1);
            }
            if (face_cnt > 0) {
                DrawPush dp_fc     = dp;
                dp_fc.sprites_addr = sp_addr + (uint64_t)sp_play1 * sizeof(SpriteRec);
                dp_fc.extra[0]     = 1.0f;
                bind_pipe(p, app->pipe_sprite);
                set_state(p, app->st_premul);
                draw_push(p, dp_fc, 6, face_cnt);
            }

            if (wc > 0) {
                bind_pipe(p, app->pipe_water);
                set_state(p, app->st_premul);
                draw_push(p, dp, 3, 1);
            }

            bind_pipe(p, app->pipe_terrain);
            set_state(p, app->st_premul);
            draw_push(p, dp, 3, 1);

            if (sp_fg1 > sp_fg0) {
                DrawPush dp_fg     = dp;
                dp_fg.sprites_addr = sp_addr + (uint64_t)sp_fg0 * sizeof(SpriteRec);
                dp_fg.extra[0]     = 1.28f;
                bind_pipe(p, app->pipe_sprite);
                set_state(p, app->st_premul);
                draw_push(p, dp_fg, 6, sp_fg1 - sp_fg0);
            }
        }

        uint32_t bloom_levels = MU_MIN((uint32_t)BLOOM_LEVELS,
                                       32u - mu_leading_zeroes_u32(MU_MAX(MU_MAX(info.width, info.height) >> 1, 1u)));
        for (uint32_t i = 0; i < bloom_levels; i++) {
            ImageSub src = i ? SUB_MIP(app->bloom_rt, (uint16_t)(i - 1u), 1) : SUB(app->color_rt);
            uint32_t sw = MU_MAX(info.width >> i, 1u), sh = MU_MAX(info.height >> i, 1u);
            DrawPush bp = dp;
            bp.u0       = image_sub_sampled_id(app->g, src);
            bp.u1       = fd->linear_samp;
            bp.extra[0] = 1.0f / (float)sw;
            bp.extra[1] = 1.0f / (float)sh;
            bp.extra[2] = 1.05f;
            bp.extra[3] = 0.45f;
            FG_PASS(app->fg, p, .name = i ? "bloom_down" : "bloom_pre",
                    .pipe = i ? app->pipe_down : app->pipe_prefilter, .state = app->st_opaque,
                    .colors = {rt_mip(fg_bloom, i, LOAD_DISCARD)},
                    .images = {i ? tex_mip(fg_bloom, i - 1u, 1u) : tex(fg_col)}) {
                draw_push(p, bp, 3, 1);
            }
        }
        for (int i = (int)bloom_levels - 1; i > 0; i--) {
            ImageSub src = SUB_MIP(app->bloom_rt, (uint16_t)i, 1);
            DrawPush bp  = dp;
            bp.u0        = image_sub_sampled_id(app->g, src);
            bp.u1        = fd->linear_samp;
            bp.extra[0]  = 1.0f / (float)MU_MAX(info.width >> (i + 1), 1u);
            bp.extra[1]  = 1.0f / (float)MU_MAX(info.height >> (i + 1), 1u);
            FG_PASS(app->fg, p, .name = "bloom_up", .pipe = app->pipe_up, .state = app->st_add,
                    .colors = {rt_mip(fg_bloom, (uint32_t)(i - 1), LOAD_KEEP)},
                    .images = {tex_mip(fg_bloom, (uint32_t)i, 1u)}) {
                draw_push(p, bp, 3, 1);
            }
        }

        bool     capture = mu_input_key_pressed(inp, MU_KEY_F2) || (shot_path && frame + 1 == frame_limit);
        uint32_t out_n   = 1u + (uint32_t)capture;
        for (uint32_t oi = 0; oi < out_n; oi++) {
            DrawPush cp    = dp;
            cp.u0          = image_sampled_id(app->g, app->color_rt);
            cp.u1          = image_sub_sampled_id(app->g, SUB(app->bloom_rt));
            cp.extra[0]    = 0.28f;
            FgImage fg_out = (oi == 0) ? fg_swapchain(app->fg, frame_image(app->g))
                                       : fg_import_ex(app->fg, app->shot_rt, VK_IMAGE_LAYOUT_UNDEFINED,
                                                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, false);
            FG_PASS(app->fg, p, .name = "composite", .pipe = app->pipe_comp, .state = app->st_opaque,
                    .colors           = {rt_write(fg_out)},
                    .images           = {tex(fg_col), tex(fg_bloom), tex(fg_paper), tex(fg_atlas), tex(fg_font)},
                    .has_side_effects = true) {
                draw_push(p, cp, 3, 1);
                if (sp_ui1 > sp_ui0) {
                    DrawPush up     = dp;
                    up.sprites_addr = sp_addr + (uint64_t)sp_ui0 * sizeof(SpriteRec);
                    up.u0           = 1u;
                    bind_pipe(p, app->pipe_sprite);
                    set_state(p, app->st_premul);
                    draw_push(p, up, 6, sp_ui1 - sp_ui0);
                }
            }
        }
        fg_execute(app->fg, NULL);

        frame_end(app->g);
        float ms_el                               = (float)(mu_clock_ns() - t_start_ns) * 1e-6f;
        app->frame_ms[app->frame_ms_idx++ % 256u] = ms_el;
        if (app->frame_ms_n < 256u)
            app->frame_ms_n++;

        if (capture) {
            shot_pixels = realloc(shot_pixels, (size_t)info.width * info.height * 4);
            Readback *rb =
                readback_image(app->g, SUB(app->shot_rt), (DataSpan){shot_pixels, info.width * info.height * 4});
            readback_ready(app->g, rb, true);
            readback_release(app->g, rb);
            const char *out_file = shot_path ? shot_path : "dawnlings_shot.png";
            stbi_write_png(out_file, (int)info.width, (int)info.height, 4, shot_pixels, (int)info.width * 4);
            printf("Wrote %s (%ux%u)\n", out_file, info.width, info.height);
        }
        frame++;
    }

    if (autoplay) {
        float p50 = 0, p95 = 0, p99 = 0;
        mu_stats_window_pcts(app->frame_ms, app->frame_ms_n, &p50, &p95, &p99);
        float mean_vx = app->spd_n ? (app->spd_sum / (float)app->spd_n) : 0.0f;
        printf("AUTOPLAY frames=%u dist=%um best=%um score=%d shrines=%d biome=%s P50=%.2fms P95=%.2fms P99=%.2fms "
               "mean_vx=%.1f peak_vx=%.1f peak_spd=%.1f\n",
               frame, app->dist_m, MU_MAX(app->dist_m, app->best_dist_m), app->ents.score, app->ents.shrines_lit,
               app->world.theme.name, p50, p95, p99, mean_vx, app->peak_vx, app->peak_spd);
    }

    gpu_wait_idle(app->g);
    int failed = gpu_error(app->g)[0] != 0;
    if (failed)
        fprintf(stderr, "dawnlings gpu error: %s\n", gpu_error(app->g));
    free(shot_pixels);
    world_free(app->g, &app->world);
    fg_destroy(app->fg);
    gpu_destroy(app->g);
    platform_destroy(app->plat);
    free(app);
    return failed;
}
#else

#ifdef DAWN_PROFILE
#define PROFILE_BEGIN(g, name) profile_begin((g), (name))
#define PROFILE_END(g)         profile_end((g))
#else
#define PROFILE_BEGIN(g, name) ((void)0)
#define PROFILE_END(g)         ((void)0)
#endif

#ifdef DAWN_VK_VALIDATION
#define ENABLE_VK_VALIDATION true
#else
#define ENABLE_VK_VALIDATION false
#endif

#define DESIGN_H     820.0f
#define MIN_VIEW_W   1200.0f
#define FIXED_DT     (1.0f / 120.0f)
#define BLOOM_LEVELS 4u

typedef struct ALIGNAS(16) SpriteVert {
    float world_uv[4];
    float color[4];
    float fx[4];
} SpriteVert;

#define FD_SIZE_ALN         1024u
#define SP_SIZE_ALN         (((uint32_t)(MAX_SPRITES * 4u * sizeof(SpriteVert)) + 255u) & ~255u)
#define BL_SIZE_ALN         (((uint32_t)(MAX_BLOB_VERTS * sizeof(BlobVert)) + 255u) & ~255u)
#define FD_OFF              0u
#define SP_OFF              FD_SIZE_ALN
#define BL_OFF              (SP_OFF + SP_SIZE_ALN)
#define FRAME_SLOT_SZ       (BL_OFF + BL_SIZE_ALN)

// Render-scale policy for the mobile GPU (Mali-G52 class). The output buffer is
// scaled once at startup; the offscreen scene resolution adapts at runtime.
#define MOBILE_OUTPUT_SCALE 0.50f
#define MOBILE_SCENE_INIT   0.70f
#define MOBILE_SCENE_MIN    0.45f
#define MOBILE_SCENE_MAX    0.90f
#define MOBILE_DYN_WINDOW   45u

typedef enum GameMode { MODE_TITLE = 0, MODE_PLAY, MODE_PAUSED, MODE_RESULTS } GameMode;

typedef struct TouchPtr {
    int32_t id;
    float   x, y;
    float   start_x, start_y;
    bool    active;
    uint8_t role; /* 0=none, 1=tilt, 2=hop, 3=split, 4=gather */
} TouchPtr;

typedef struct App {
    struct android_app *android;
    Gpu                *g;
    Fg                 *fg;
    VkSurfaceKHR        surface;
    bool                built, have_surface, pipe_saved;

    Sampler   samp_lin, samp_near, samp_rep;
    Image     color_rt, bloom_rt;
    uint32_t  rt_w, rt_h;
    int32_t   win_w, win_h; // natural window size (touch coordinate space)
    float     out_scale;    // swapchain buffer scale relative to the window
    float     scene_scale;  // offscreen scene scale relative to the output
    uint32_t  dyn_count;    // frames since the last dynamic-resolution step
    bool      dyn_dirty;    // scene target must be recreated before the next frame
    Buffer    frame_bufs[FRAMES_IN_FLIGHT];
    uint8_t  *frame_ptrs[FRAMES_IN_FLIGHT];
    Buffer    quad_idx_buf;
    uint32_t  frame_idx;
    SpriteRec sp_scratch[MAX_SPRITES];

    Pipe      pipe_sky, pipe_back, pipe_terrain, pipe_water, pipe_sprite, pipe_sprite_comp, pipe_blob;
    Pipe      pipe_prefilter, pipe_down, pipe_up, pipe_comp;
    DrawState st_opaque, st_premul, st_add;
    BindGroup bg_bloom_pre;
    BindGroup bg_comp[FRAMES_IN_FLIGHT];
    BindGroup bg_ui_atlas[FRAMES_IN_FLIGHT], bg_ui_font[FRAMES_IN_FLIGHT];
    BindGroup bg_scene_marks[FRAMES_IN_FLIGHT], bg_scene_atlas[FRAMES_IN_FLIGHT];
    uint32_t  bg_chunks[4];
    bool      bg_scene_ready;

    Assets        as;
    World         world;
    WorldGenState gen;
    Physics       phys;
    Blobs         blobs;
    Entities      ents;
    ParticlePool  parts;

    BiomeId   last_biome;
    GameMode  mode;
    bool      asleep;
    float     time, play_time, card_t;
    float     dawn, dawn_boost, fixed_acc;
    FormKind  form;
    float     form_t;
    CamSpring cam;
    float     cam_x, cam_y, cam_zoom, cam_tilt, cam_shake;

    uint32_t debug_vis;
    float    frame_ms[120];
    uint32_t frame_ms_n, frame_ms_idx;

    uint64_t run_seed;
    uint32_t dist_m, best_dist_m;
    int32_t  best_score;

    TouchPtr touches[8];
    float    touch_tilt, pad_anchor_x, pad_anchor_y;
    bool     pad_active;
    bool     touch_hop, prev_touch_hop, touch_split_req, touch_gather;
    double   last_t;
} App;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void data_file_path(const App *a, const char *name, char *out, size_t cap) {
    out[0] = '\0';
    if (a->android && a->android->activity && a->android->activity->internalDataPath &&
        a->android->activity->internalDataPath[0]) {
        snprintf(out, cap, "%s/%s", a->android->activity->internalDataPath, name);
    }
}

static void save_pipe_cache(App *a) {
    char p[512];
    data_file_path(a, "vk_pipe.bin", p, sizeof p);
    if (!p[0] || !a->g)
        return;
    size_t sz = gpu_save_pipeline_cache(a->g, NULL, 0);
    if (!sz || sz > (4u << 20))
        return;
    void *buf = malloc(sz);
    if (!buf)
        return;
    size_t n = gpu_save_pipeline_cache(a->g, buf, sz);
    if (n > 0) {
        FILE *f = fopen(p, "wb");
        if (f) {
            fwrite(buf, 1, n, f);
            fclose(f);
        }
    }
    free(buf);
    a->pipe_saved = true;
}

static void trigger_haptic(App *a, int kind) {
    if (!a->android || !a->android->activity || !a->android->activity->clazz)
        return;
    JavaVM *vm       = a->android->activity->vm;
    JNIEnv *env      = NULL;
    bool    attached = false;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK)
            return;
        attached = true;
    }
    if ((*env)->PushLocalFrame(env, 8) == JNI_OK) {
        jobject   act     = a->android->activity->clazz;
        jclass    act_cls = (*env)->GetObjectClass(env, act);
        jmethodID get_win = act_cls ? (*env)->GetMethodID(env, act_cls, "getWindow", "()Landroid/view/Window;") : NULL;
        jobject   win     = get_win ? (*env)->CallObjectMethod(env, act, get_win) : NULL;
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            win = NULL;
        }
        jclass    win_cls = win ? (*env)->GetObjectClass(env, win) : NULL;
        jmethodID get_dec = win_cls ? (*env)->GetMethodID(env, win_cls, "getDecorView", "()Landroid/view/View;") : NULL;
        jobject   dec     = get_dec ? (*env)->CallObjectMethod(env, win, get_dec) : NULL;
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            dec = NULL;
        }
        if (dec) {
            jclass    vcls = (*env)->GetObjectClass(env, dec);
            jmethodID perf = vcls ? (*env)->GetMethodID(env, vcls, "performHapticFeedback", "(I)Z") : NULL;
            if (perf)
                (void)(*env)->CallBooleanMethod(env, dec, perf, kind ? 1 : 4);
            if ((*env)->ExceptionCheck(env))
                (*env)->ExceptionClear(env);
        }
        (*env)->PopLocalFrame(env, NULL);
    }
    if (attached)
        (*vm)->DetachCurrentThread(vm);
}

static void ui_sprite(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp, float x, float y,
                      float h_px, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp)
        return;
    float w_px    = h_px * (sp->w / fmaxf(sp->h, 1.0f));
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = {x, y, w_px, h_px},
        .anchor_rot = {0.5f, 0.5f, 0.0f, 0.0f},
        .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
        .color      = {r, g, b, a},
        .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
    };
}

static void ui_sprite_rot(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp, float x, float y,
                          float h_px, float rot, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp)
        return;
    float w_px    = h_px * (sp->w / fmaxf(sp->h, 1.0f));
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = {x, y, w_px, h_px},
        .anchor_rot = {0.5f, 0.5f, rot, 0.0f},
        .uv         = {sp->u0, sp->v0, sp->u1, sp->v1},
        .color      = {r, g, b, a},
        .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
    };
}

static void ui_text(const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const char *txt, float x,
                    float y, float px_h, int align, float r, float g, float b, float a, bool shadow) {
    float scale   = px_h / fmaxf(as->font_size, 1.0f);
    float total_w = 0.0f;
    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < MAX_GLYPHS && as->glyphs[c].valid)
            total_w += as->glyphs[c].adv * scale;
    }
    int passes = shadow ? 2 : 1;
    for (int pass = 0; pass < passes; pass++) {
        float off = (shadow && pass == 0) ? 2.0f : 0.0f;
        float cr  = (shadow && pass == 0) ? 0.05f : r;
        float cg  = (shadow && pass == 0) ? 0.03f : g;
        float cb  = (shadow && pass == 0) ? 0.12f : b;
        float ca  = (shadow && pass == 0) ? a * 0.72f : a;
        float cx  = x + off;
        if (align == 0)
            cx -= total_w * 0.5f;
        else if (align > 0)
            cx -= total_w;
        for (const char *p = txt; *p; p++) {
            uint8_t c = (uint8_t)*p;
            if (c >= MAX_GLYPHS || !as->glyphs[c].valid)
                continue;
            const GlyphInfo *gi = &as->glyphs[c];
            if (*cnt < max_cnt && c != ' ') {
                out[(*cnt)++] = (SpriteRec){
                    .pos_size   = {cx + gi->bx * scale, y + off + gi->by * scale, gi->w * scale, gi->h * scale},
                    .anchor_rot = {0.0f, 0.0f, 0.0f, 0.0f},
                    .uv         = {gi->u0, gi->v0, gi->u1, gi->v1},
                    .color      = {cr, cg, cb, ca},
                    .fx         = {2.0f, 0.0f, 0.0f, 0.0f},
                };
            }
            cx += gi->adv * scale;
        }
    }
}

typedef struct DawnSave {
    uint32_t magic;
    uint32_t best_dist_m;
    int32_t  best_score;
} DawnSave;

static void load_save(App *a) {
    char p[512];
    data_file_path(a, "dawn_save.bin", p, sizeof p);
    if (!p[0])
        return;
    FILE *f = fopen(p, "rb");
    if (!f)
        return;
    DawnSave s = {0};
    if (fread(&s, sizeof s, 1, f) == 1 && s.magic == 0x4441574Fu) {
        a->best_dist_m = s.best_dist_m;
        a->best_score  = s.best_score;
    }
    fclose(f);
}

static void write_save(App *a) {
    if (a->dist_m > a->best_dist_m)
        a->best_dist_m = a->dist_m;
    if (a->ents.score > a->best_score)
        a->best_score = a->ents.score;
    char p[512];
    data_file_path(a, "dawn_save.bin", p, sizeof p);
    if (!p[0])
        return;
    FILE *f = fopen(p, "wb");
    if (!f)
        return;
    DawnSave s = {0x4441574Fu, a->best_dist_m, a->best_score};
    fwrite(&s, sizeof s, 1, f);
    fclose(f);
}

static void start_journey(App *app, float dawn_val) {
    gpu_wait_idle(app->g);
    world_free(app->g, &app->world);
    uint64_t seed = 0xDA001000ULL ^ (uint64_t)(now_s() * 1000.0);
    app->run_seed = seed;
    journey_start(seed, &app->world, &app->phys, &app->ents, &app->gen);
    for (uint32_t c = 0; c < WORLD_CHUNKS; c++)
        world_upload_chunk(app->g, &app->world, c);
    world_upload_pal(app->g, &app->world);
    world_upload_wake(app->g, &app->world, 0.0f, true);
    if (gpu_error(app->g)[0])
        LOGE("world upload failed: %s", gpu_error(app->g));

    blobs_init(&app->blobs);
    memset(&app->parts, 0, sizeof app->parts);
    mu_pcg32_init(&app->parts.rng, seed ^ 131ULL, 3u);

    app->asleep     = dawn_val <= 0.01f;
    app->play_time  = 0.0f;
    app->dist_m     = 0u;
    app->card_t     = 3.2f;
    app->dawn       = dawn_val;
    app->dawn_boost = dawn_val;
    app->form       = FORM_NONE;
    app->form_t     = 0.0f;
    app->fixed_acc  = 0.0f;
    app->cam_x      = app->ents.start_x + 110.0f;
    app->cam_y      = app->ents.start_y - 55.0f;
    app->cam_zoom   = 1.0f;
    app->cam_tilt   = 0.0f;
    app->cam_shake  = 0.0f;
    cam_spring_init(&app->cam, app->cam_x, app->cam_y, 1.0f);
    app->last_biome     = app->world.theme.id;
    app->prev_touch_hop = false;
}

static void mobile_scene_size(const App *a, uint32_t out_w, uint32_t out_h, uint32_t *rw, uint32_t *rh) {
    uint32_t w = (uint32_t)((float)out_w * a->scene_scale + 0.5f);
    uint32_t h = (uint32_t)((float)out_h * a->scene_scale + 0.5f);
    w          = (w + 7u) & ~7u;
    h          = (h + 7u) & ~7u;
    if (w < 320u)
        w = out_w;
    if (h < 240u)
        h = out_h;
    *rw = w;
    *rh = h;
}

static bool create_vk_surface(App *a) {
    VkAndroidSurfaceCreateInfoKHR ci = {
        .sType  = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = a->android->window,
    };
    PFN_vkCreateAndroidSurfaceKHR make =
        (PFN_vkCreateAndroidSurfaceKHR)vkGetInstanceProcAddr(gpu_raw_instance(a->g), "vkCreateAndroidSurfaceKHR");
    if (!make || make(gpu_raw_instance(a->g), &ci, NULL, &a->surface) != VK_SUCCESS) {
        LOGE("vkCreateAndroidSurfaceKHR failed");
        return false;
    }
    return true;
}

static void rebuild_rt_bind_groups(App *app) {
    if (HANDLE_VALID(app->bg_bloom_pre)) {
        bind_group_destroy(app->g, app->bg_bloom_pre);
        app->bg_bloom_pre = BIND_GROUP_NIL;
    }
    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        if (HANDLE_VALID(app->bg_comp[i])) {
            bind_group_destroy(app->g, app->bg_comp[i]);
            app->bg_comp[i] = BIND_GROUP_NIL;
        }
    }
    app->bg_bloom_pre = bind_group_create(app->g, &(BindGroupDesc){
                                                      .name     = "bloom_pre",
                                                      .images   = {[0] = SUB(app->color_rt)},
                                                      .samplers = {[0] = app->samp_lin},
                                                  });
    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        app->bg_comp[i] = bind_group_create(app->g, &(BindGroupDesc){
                                                        .name   = "comp",
                                                        .images = {[0] = SUB(app->color_rt), [1] = SUB(app->bloom_rt)},
                                                        .samplers = {[0] = app->samp_lin, [1] = app->samp_rep},
                                                        .ubo      = RANGE_AT(app->frame_bufs[i], FD_OFF, FD_SIZE_ALN),
                                                    });
    }
}

static void rebuild_scene_bind_groups(App *app, uint32_t s0, uint32_t s1, uint32_t s2, uint32_t s3) {
    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        if (HANDLE_VALID(app->bg_scene_marks[i])) {
            bind_group_destroy(app->g, app->bg_scene_marks[i]);
            app->bg_scene_marks[i] = BIND_GROUP_NIL;
        }
        if (HANDLE_VALID(app->bg_scene_atlas[i])) {
            bind_group_destroy(app->g, app->bg_scene_atlas[i]);
            app->bg_scene_atlas[i] = BIND_GROUP_NIL;
        }
        app->bg_scene_marks[i] = bind_group_create(app->g, &(BindGroupDesc){
                                                               .name     = "scene_marks",
                                                               .images   = {[0] = SUB(app->as.paper_img),
                                                                            [1] = SUB(app->world.sdf_chunks[s0]),
                                                                            [2] = SUB(app->world.sdf_chunks[s1]),
                                                                            [3] = SUB(app->world.sdf_chunks[s2]),
                                                                            [4] = SUB(app->world.sdf_chunks[s3]),
                                                                            [5] = SUB(app->world.pal_tex),
                                                                            [7] = SUB(app->as.marks_img)},
                                                               .samplers = {[0] = app->samp_lin, [1] = app->samp_rep},
                                                               .ubo = RANGE_AT(app->frame_bufs[i], FD_OFF, FD_SIZE_ALN),
                                                           });
        app->bg_scene_atlas[i] = bind_group_create(app->g, &(BindGroupDesc){
                                                               .name     = "scene_atlas",
                                                               .images   = {[0] = SUB(app->as.paper_img),
                                                                            [1] = SUB(app->world.sdf_chunks[s0]),
                                                                            [2] = SUB(app->world.sdf_chunks[s1]),
                                                                            [3] = SUB(app->world.sdf_chunks[s2]),
                                                                            [4] = SUB(app->world.sdf_chunks[s3]),
                                                                            [5] = SUB(app->world.pal_tex),
                                                                            [7] = SUB(app->as.atlas_img)},
                                                               .samplers = {[0] = app->samp_lin, [1] = app->samp_rep},
                                                               .ubo = RANGE_AT(app->frame_bufs[i], FD_OFF, FD_SIZE_ALN),
                                                           });
    }
    app->bg_chunks[0]   = s0;
    app->bg_chunks[1]   = s1;
    app->bg_chunks[2]   = s2;
    app->bg_chunks[3]   = s3;
    app->bg_scene_ready = true;
}

static bool build_app(App *app) {
    uint32_t w = (uint32_t)ANativeWindow_getWidth(app->android->window);
    uint32_t h = (uint32_t)ANativeWindow_getHeight(app->android->window);
    if (!w || !h) {
        w = 1340;
        h = 800;
    }
    app->win_w = (int32_t)w;
    app->win_h = (int32_t)h;

    // Render the swapchain below native resolution; SurfaceFlinger upscales it
    // for free. This is the single largest win because the composite pass runs
    // at output resolution.
    app->out_scale   = MOBILE_OUTPUT_SCALE;
    app->scene_scale = MOBILE_SCENE_INIT;
    uint32_t out_w   = (uint32_t)((float)w * app->out_scale + 0.5f);
    uint32_t out_h   = (uint32_t)((float)h * app->out_scale + 0.5f);
    if (out_w < 640u || out_h < 360u) {
        out_w          = w;
        out_h          = h;
        app->out_scale = 1.0f;
    }
    if (ANativeWindow_setBuffersGeometry(app->android->window, (int32_t)out_w, (int32_t)out_h, 0) != 0) {
        LOGW("setBuffersGeometry failed, using native output");
        out_w          = w;
        out_h          = h;
        app->out_scale = 1.0f;
    }

    void  *pc_buf = NULL;
    size_t pc_sz  = 0;
    char   p[512];
    data_file_path(app, "vk_pipe.bin", p, sizeof p);
    if (p[0]) {
        FILE *f = fopen(p, "rb");
        if (f) {
            if (fseek(f, 0, SEEK_END) == 0) {
                long sz = ftell(f);
                if (sz > 0 && sz <= (4L << 20) && fseek(f, 0, SEEK_SET) == 0) {
                    pc_buf = malloc((size_t)sz);
                    if (pc_buf && fread(pc_buf, 1, (size_t)sz, f) == (size_t)sz)
                        pc_sz = (size_t)sz;
                    else {
                        free(pc_buf);
                        pc_buf = NULL;
                    }
                }
            }
            fclose(f);
        }
    }

    app->g = gpu_create(&(GpuDesc){
        .name                   = TAG,
        .width                  = out_w,
        .height                 = out_h,
        .enable_validation      = ENABLE_VK_VALIDATION,
        .vsync                  = true,
        .prefer_srgb_swapchain  = true,
        .enable_async_frames    = true,
        .size_of_staging_pool   = 16u << 20,
        .initial_pipeline_cache = {pc_buf, (uint32_t)pc_sz},
    });
    free(pc_buf);
    if (!app->g || !create_vk_surface(app) || !gpu_set_surface(app->g, app->surface)) {
        if (!app->g)
            LOGE("gpu init failed: gpu_create returned null (see vk_mobile)");
        else
            LOGE("gpu init failed: %s", gpu_error(app->g));
        return false;
    }

    GpuInfo gi = gpu_info(app->g);
    LOGI("GPU=%s %ux%u vk=%u.%u astc=%d etc2=%d", gi.name, gi.width, gi.height,
         VK_API_VERSION_MAJOR(gi.vulkan_api_version), VK_API_VERSION_MINOR(gi.vulkan_api_version),
         gi.texture_astc ? 1 : 0, gi.texture_etc2 ? 1 : 0);

    assets_set_android_manager(app->android->activity->assetManager);
    assets_load(app->g, &app->as);
    app->fg = fg_create(app->g);
    if (gpu_error(app->g)[0])
        LOGE("asset upload failed: %s", gpu_error(app->g));

    app->samp_lin  = sampler_create(app->g, &(SamplerDesc){
                                                .min_filter = FILT_LINEAR,
                                                .mag_filter = FILT_LINEAR,
                                                .mip_filter = FILT_NEAREST,
                                                .addr_u     = ADDR_CLAMP,
                                                .addr_v     = ADDR_CLAMP,
                                                .addr_w     = ADDR_CLAMP,
                                                .max_lod    = 16.0f,
                                            });
    app->samp_near = sampler_nearest_clamp(app->g);
    app->samp_rep  = sampler_create(app->g, &(SamplerDesc){
                                                .min_filter = FILT_LINEAR,
                                                .mag_filter = FILT_LINEAR,
                                                .mip_filter = FILT_NEAREST,
                                                .addr_u     = ADDR_REPEAT,
                                                .addr_v     = ADDR_REPEAT,
                                                .addr_w     = ADDR_REPEAT,
                                                .max_lod    = 16.0f,
                                            });

    mobile_scene_size(app, gi.width, gi.height, &app->rt_w, &app->rt_h);
    app->color_rt = image_create(app->g, &(ImageDesc){
                                             .name   = "color",
                                             .width  = app->rt_w,
                                             .height = app->rt_h,
                                             .format = FMT_RGBA8_SRGB,
                                             .usage  = IMG_ATTACH | IMG_SAMPLED,
                                         });
    app->bloom_rt = image_create(app->g, &(ImageDesc){
                                             .name   = "bloom",
                                             .width  = MU_MAX(app->rt_w >> 2, 1u),
                                             .height = MU_MAX(app->rt_h >> 2, 1u),
                                             .mips   = 1u,
                                             .format = FMT_RGBA8_SRGB,
                                             .usage  = IMG_ATTACH | IMG_SAMPLED,
                                         });

    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        app->frame_bufs[i] = buffer_create(app->g, &(BufferDesc){
                                                       .name         = "frame",
                                                       .size         = FRAME_SLOT_SZ,
                                                       .usage        = BUF_DEVICE | BUF_UNIFORM | BUF_VERTEX,
                                                       .host_visible = true,
                                                   });
        app->frame_ptrs[i] = (uint8_t *)buffer_info(app->g, app->frame_bufs[i]).mapped;
        if (!app->frame_ptrs[i]) {
            LOGE("buffer map failed");
            return false;
        }
    }
    app->quad_idx_buf = buffer_create(app->g, &(BufferDesc){
                                                  .name         = "quad_idx",
                                                  .size         = MAX_SPRITES * 6u * sizeof(uint16_t),
                                                  .usage        = BUF_INDEX,
                                                  .host_visible = true,
                                              });
    {
        uint16_t *iq = (uint16_t *)buffer_info(app->g, app->quad_idx_buf).mapped;
        if (!iq) {
            LOGE("quad index map failed");
            return false;
        }
        for (uint32_t i = 0; i < MAX_SPRITES; i++) {
            uint16_t base   = (uint16_t)(i * 4u);
            iq[i * 6u + 0u] = (uint16_t)(base + 0u);
            iq[i * 6u + 1u] = (uint16_t)(base + 1u);
            iq[i * 6u + 2u] = (uint16_t)(base + 2u);
            iq[i * 6u + 3u] = (uint16_t)(base + 2u);
            iq[i * 6u + 4u] = (uint16_t)(base + 1u);
            iq[i * 6u + 5u] = (uint16_t)(base + 3u);
        }
    }

    ShaderId vs_scr = shader_load(
        app->g,
        &(ShaderDesc){.code = {vs_screen_spv, sizeof vs_screen_spv}, .entry = "vs_screen", .stage = STAGE_VERTEX});
    ShaderId fs_sky = shader_load(
        app->g, &(ShaderDesc){.code = {fs_sky_spv, sizeof fs_sky_spv}, .entry = "fs_sky", .stage = STAGE_FRAGMENT});
    ShaderId fs_back = shader_load(
        app->g, &(ShaderDesc){.code = {fs_back_spv, sizeof fs_back_spv}, .entry = "fs_back", .stage = STAGE_FRAGMENT});
    ShaderId fs_terr = shader_load(
        app->g,
        &(ShaderDesc){.code = {fs_terrain_spv, sizeof fs_terrain_spv}, .entry = "fs_terrain", .stage = STAGE_FRAGMENT});
    ShaderId fs_wat = shader_load(
        app->g,
        &(ShaderDesc){.code = {fs_water_spv, sizeof fs_water_spv}, .entry = "fs_water", .stage = STAGE_FRAGMENT});
    ShaderId vs_spr = shader_load(
        app->g,
        &(ShaderDesc){.code = {vs_sprite_spv, sizeof vs_sprite_spv}, .entry = "vs_sprite", .stage = STAGE_VERTEX});
    ShaderId fs_spr = shader_load(
        app->g,
        &(ShaderDesc){.code = {fs_sprite_spv, sizeof fs_sprite_spv}, .entry = "fs_sprite", .stage = STAGE_FRAGMENT});
    ShaderId vs_blb = shader_load(
        app->g, &(ShaderDesc){.code = {vs_blob_spv, sizeof vs_blob_spv}, .entry = "vs_blob", .stage = STAGE_VERTEX});
    ShaderId fs_blb = shader_load(
        app->g, &(ShaderDesc){.code = {fs_blob_spv, sizeof fs_blob_spv}, .entry = "fs_blob", .stage = STAGE_FRAGMENT});
    ShaderId fs_pre = shader_load(app->g, &(ShaderDesc){.code = {fs_bloom_prefilter_spv, sizeof fs_bloom_prefilter_spv},
                                                        .entry = "fs_bloom_prefilter",
                                                        .stage = STAGE_FRAGMENT});
    ShaderId fs_down = shader_load(app->g, &(ShaderDesc){.code  = {fs_bloom_down_spv, sizeof fs_bloom_down_spv},
                                                         .entry = "fs_bloom_down",
                                                         .stage = STAGE_FRAGMENT});
    ShaderId fs_up   = shader_load(app->g, &(ShaderDesc){.code  = {fs_bloom_up_spv, sizeof fs_bloom_up_spv},
                                                         .entry = "fs_bloom_up",
                                                         .stage = STAGE_FRAGMENT});
    ShaderId fs_comp = shader_load(app->g, &(ShaderDesc){.code  = {fs_composite_spv, sizeof fs_composite_spv},
                                                         .entry = "fs_composite",
                                                         .stage = STAGE_FRAGMENT});

    app->st_opaque               = draw_state_opaque(SC_1, CULL_NONE);
    app->st_opaque.depth_compare = CMP_NONE;
    app->st_opaque.depth_write   = 0;
    app->st_premul               = app->st_opaque;
    app->st_premul.blend         = BLEND_PREMUL;
    app->st_add                  = app->st_opaque;
    app->st_add.blend            = BLEND_ADD;

    PassFormat fmt_scene = {.colors = {FMT_RGBA8_SRGB}, .color_count = 1};
    PassFormat fmt_bloom = {.colors = {FMT_RGBA8_SRGB}, .color_count = 1};
    PassFormat fmt_comp  = {.colors = {frame_format(app->g)}, .color_count = 1};

    VertexLayout vl_sprite = {
        .strides = {(uint16_t)sizeof(SpriteVert), 0},
        .attribs =
            {
                {.location = 0,
                 .binding  = 0,
                 .offset   = (uint16_t)offsetof(SpriteVert, world_uv),
                 .format   = ATTR_FLOAT32x4},
                {.location = 1,
                 .binding  = 0,
                 .offset   = (uint16_t)offsetof(SpriteVert, color),
                 .format   = ATTR_FLOAT32x4},
                {.location = 2, .binding = 0, .offset = (uint16_t)offsetof(SpriteVert, fx), .format = ATTR_FLOAT32x4},
            },
        .attrib_count = 3,
    };
    VertexLayout vl_blob = {
        .strides = {(uint16_t)sizeof(BlobVert), 0},
        .attribs =
            {
                {.location = 0, .binding = 0, .offset = (uint16_t)offsetof(BlobVert, pos_uv), .format = ATTR_FLOAT32x4},
                {.location = 1, .binding = 0, .offset = (uint16_t)offsetof(BlobVert, g_mode), .format = ATTR_FLOAT32x4},
                {.location = 2,
                 .binding  = 0,
                 .offset   = (uint16_t)offsetof(BlobVert, col_top),
                 .format   = ATTR_FLOAT32x4},
                {.location = 3,
                 .binding  = 0,
                 .offset   = (uint16_t)offsetof(BlobVert, col_bot),
                 .format   = ATTR_FLOAT32x4},
            },
        .attrib_count = 4,
    };

    app->pipe_sky = pipe_create(
        app->g,
        &(PipeDesc){.name = "sky", .vertex = vs_scr, .fragment = fs_sky, .state = app->st_opaque, .format = fmt_scene});
    app->pipe_back = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "back", .vertex = vs_scr, .fragment = fs_back, .state = app->st_premul, .format = fmt_scene});
    app->pipe_terrain = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "terrain", .vertex = vs_scr, .fragment = fs_terr, .state = app->st_premul, .format = fmt_scene});
    app->pipe_water = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "water", .vertex = vs_scr, .fragment = fs_wat, .state = app->st_premul, .format = fmt_scene});
    app->pipe_sprite      = pipe_create(app->g, &(PipeDesc){.name          = "sprite",
                                                            .vertex        = vs_spr,
                                                            .fragment      = fs_spr,
                                                            .state         = app->st_premul,
                                                            .format        = fmt_scene,
                                                            .vertex_layout = vl_sprite});
    app->pipe_sprite_comp = pipe_create(app->g, &(PipeDesc){.name          = "sprite_comp",
                                                            .vertex        = vs_spr,
                                                            .fragment      = fs_spr,
                                                            .state         = app->st_premul,
                                                            .format        = fmt_comp,
                                                            .vertex_layout = vl_sprite});
    app->pipe_blob        = pipe_create(app->g, &(PipeDesc){.name          = "blob",
                                                            .vertex        = vs_blb,
                                                            .fragment      = fs_blb,
                                                            .state         = app->st_premul,
                                                            .format        = fmt_scene,
                                                            .vertex_layout = vl_blob});
    app->pipe_prefilter   = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "b_pre", .vertex = vs_scr, .fragment = fs_pre, .state = app->st_opaque, .format = fmt_bloom});
    app->pipe_down = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "b_down", .vertex = vs_scr, .fragment = fs_down, .state = app->st_opaque, .format = fmt_bloom});
    app->pipe_up = pipe_create(
        app->g,
        &(PipeDesc){.name = "b_up", .vertex = vs_scr, .fragment = fs_up, .state = app->st_add, .format = fmt_bloom});
    app->pipe_comp = pipe_create(
        app->g,
        &(PipeDesc){
            .name = "comp", .vertex = vs_scr, .fragment = fs_comp, .state = app->st_opaque, .format = fmt_comp});

    load_save(app);
    start_journey(app, 0.0f);

    rebuild_rt_bind_groups(app);
    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; ++i) {
        app->bg_ui_atlas[i] = bind_group_create(app->g, &(BindGroupDesc){
                                                            .name     = "ui_atlas",
                                                            .images   = {[7] = SUB(app->as.atlas_img)},
                                                            .samplers = {[0] = app->samp_lin, [1] = app->samp_rep},
                                                            .ubo = RANGE_AT(app->frame_bufs[i], FD_OFF, FD_SIZE_ALN),
                                                        });
        app->bg_ui_font[i]  = bind_group_create(app->g, &(BindGroupDesc){
                                                            .name     = "ui_font",
                                                            .images   = {[7] = SUB(app->as.font_img)},
                                                            .samplers = {[0] = app->samp_lin, [1] = app->samp_rep},
                                                            .ubo = RANGE_AT(app->frame_bufs[i], FD_OFF, FD_SIZE_ALN),
                                                        });
    }
    rebuild_scene_bind_groups(app, 0u, 1u, 2u, 3u);
    app->mode         = MODE_TITLE;
    app->last_t       = now_s();
    app->built        = true;
    app->have_surface = true;
    LOGI("Dawnlings endless mobile initialized");
    return true;
}

static void update_touch_actions(App *app) {
    GpuInfo info = gpu_info(app->g);
    float   w = (float)info.width, h = (float)info.height;
    float   sc = MU_CLAMP(h / 720.0f, 0.7f, 1.8f);

    float hop_x = w - 98.0f * sc, hop_y = h - 102.0f * sc, hop_r = 90.0f * sc;
    float gath_x = w - 216.0f * sc, gath_y = h - 86.0f * sc, gath_r = 66.0f * sc;
    float spl_x = w - 186.0f * sc, spl_y = h - 196.0f * sc, spl_r = 66.0f * sc;
    float span = 52.0f * sc;

    app->touch_tilt   = 0.0f;
    app->touch_hop    = false;
    app->touch_gather = false;
    app->pad_active   = false;

    for (int i = 0; i < 8; i++) {
        TouchPtr *t = &app->touches[i];
        if (!t->active)
            continue;
        if (t->role == 1) {
            float dx = t->x - t->start_x;
            if (fabsf(dx) > span) {
                t->start_x = t->x - (dx > 0.0f ? span : -span);
                dx         = t->x - t->start_x;
            }
            float raw         = MU_CLAMP(dx / span, -1.0f, 1.0f);
            float adz         = fmaxf(0.0f, (fabsf(raw) - 0.03f) / 0.97f);
            app->touch_tilt   = (raw >= 0.0f ? 1.0f : -1.0f) * adz;
            app->pad_anchor_x = t->start_x;
            app->pad_anchor_y = t->start_y;
            app->pad_active   = true;
        } else if (t->role == 2) {
            app->touch_hop = true;
        } else if (t->role == 4) {
            app->touch_gather = true;
        } else if (t->role == 0) {
            if (hypotf(t->x - hop_x, t->y - hop_y) <= hop_r) {
                t->role        = 2;
                app->touch_hop = true;
            } else if (hypotf(t->x - gath_x, t->y - gath_y) <= gath_r) {
                t->role           = 4;
                app->touch_gather = true;
            } else if (hypotf(t->x - spl_x, t->y - spl_y) <= spl_r) {
                t->role              = 3;
                app->touch_split_req = true;
            } else if (t->x < w * 0.48f) {
                t->role           = 1;
                t->start_x        = MU_CLAMP(t->x, 70.0f * sc, w * 0.44f);
                t->start_y        = MU_CLAMP(t->y, h * 0.45f, h - 70.0f * sc);
                app->pad_anchor_x = t->start_x;
                app->pad_anchor_y = t->start_y;
                app->pad_active   = true;
            }
        }
    }
}

static void handle_touch_down(App *app, int32_t id, float x, float y) {
    GpuInfo info = gpu_info(app->g);
    float   w = (float)info.width, h = (float)info.height;
    float   sc = MU_CLAMP(h / 720.0f, 0.7f, 1.8f);

    if (app->mode == MODE_TITLE) {
        app->mode   = MODE_PLAY;
        app->card_t = 3.0f;
        trigger_haptic(app, 0);
        return;
    }
    if (app->mode == MODE_PAUSED) {
        if (y < h * 0.50f)
            app->mode = MODE_PLAY;
        else {
            start_journey(app, 0.0f);
            app->mode = MODE_PLAY;
        }
        trigger_haptic(app, 0);
        return;
    }
    if (app->mode == MODE_RESULTS) {
        start_journey(app, 0.0f);
        app->mode = MODE_PLAY;
        trigger_haptic(app, 1);
        return;
    }

    if (x > w - 160.0f * sc && y < 82.0f * sc) {
        app->mode = MODE_PAUSED;
        trigger_haptic(app, 0);
        return;
    }
    if (x < 340.0f * sc && y < 74.0f * sc) {
        app->debug_vis = (app->debug_vis + 1u) % 3u;
        trigger_haptic(app, 0);
        return;
    }

    for (int i = 0; i < 8; i++) {
        if (!app->touches[i].active) {
            app->touches[i] =
                (TouchPtr){.id = id, .x = x, .y = y, .start_x = x, .start_y = y, .active = true, .role = 0};
            break;
        }
    }
    update_touch_actions(app);
}

static void input_to_output_space(const App *app, float *x, float *y) {
    GpuInfo info = gpu_info(app->g);
    if (app->win_w > 0 && app->win_h > 0 && info.width > 0 && info.height > 0) {
        *x *= (float)info.width / (float)app->win_w;
        *y *= (float)info.height / (float)app->win_h;
    }
}

static int32_t on_input(struct android_app *android, AInputEvent *ev) {
    App *app = (App *)android->userData;
    if (!app || !app->built || AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION)
        return 0;

    int32_t action = AMotionEvent_getAction(ev);
    int32_t kind   = action & AMOTION_EVENT_ACTION_MASK;
    int32_t idx    = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;

    if (kind == AMOTION_EVENT_ACTION_DOWN || kind == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        int32_t pid = AMotionEvent_getPointerId(ev, idx);
        float   x = AMotionEvent_getX(ev, idx), y = AMotionEvent_getY(ev, idx);
        input_to_output_space(app, &x, &y);
        handle_touch_down(app, pid, x, y);
    } else if (kind == AMOTION_EVENT_ACTION_UP || kind == AMOTION_EVENT_ACTION_POINTER_UP ||
               kind == AMOTION_EVENT_ACTION_CANCEL) {
        int32_t pid = AMotionEvent_getPointerId(ev, idx);
        for (int i = 0; i < 8; i++) {
            if (app->touches[i].active && app->touches[i].id == pid)
                app->touches[i].active = false;
        }
        if (kind == AMOTION_EVENT_ACTION_CANCEL) {
            for (int i = 0; i < 8; i++)
                app->touches[i].active = false;
        }
        update_touch_actions(app);
    } else if (kind == AMOTION_EVENT_ACTION_MOVE) {
        size_t pc = AMotionEvent_getPointerCount(ev);
        for (size_t k = 0; k < pc; k++) {
            int32_t pid = AMotionEvent_getPointerId(ev, k);
            float   px = AMotionEvent_getX(ev, k), py = AMotionEvent_getY(ev, k);
            input_to_output_space(app, &px, &py);
            for (int i = 0; i < 8; i++) {
                if (app->touches[i].active && app->touches[i].id == pid) {
                    app->touches[i].x = px;
                    app->touches[i].y = py;
                }
            }
        }
        update_touch_actions(app);
    }
    return 1;
}

static void on_cmd(struct android_app *android, int32_t cmd) {
    App *app = (App *)android->userData;
    switch (cmd) {
    case APP_CMD_INIT_WINDOW:
        if (!android->window)
            break;
        if (!app->built)
            build_app(app);
        else if (!app->have_surface) {
            if (app->win_w > 0 && app->win_h > 0 && app->out_scale < 0.999f) {
                uint32_t ow = (uint32_t)((float)app->win_w * app->out_scale + 0.5f);
                uint32_t oh = (uint32_t)((float)app->win_h * app->out_scale + 0.5f);
                if (ow >= 640u && oh >= 360u)
                    ANativeWindow_setBuffersGeometry(android->window, (int32_t)ow, (int32_t)oh, 0);
            }
            uint32_t w = (uint32_t)ANativeWindow_getWidth(android->window);
            uint32_t h = (uint32_t)ANativeWindow_getHeight(android->window);
            if (create_vk_surface(app) && gpu_resume(app->g, app->surface, w, h)) {
                app->have_surface = true;
                app->dyn_dirty    = true;
            }
        }
        app->last_t = now_s();
        break;
    case APP_CMD_TERM_WINDOW:
        if (app->g && app->have_surface) {
            if (!app->pipe_saved)
                save_pipe_cache(app);
            gpu_suspend(app->g);
            if (app->surface)
                vkDestroySurfaceKHR(gpu_raw_instance(app->g), app->surface, NULL);
            app->surface      = VK_NULL_HANDLE;
            app->have_surface = false;
        }
        break;
    case APP_CMD_PAUSE:
        if (app->g && !app->pipe_saved)
            save_pipe_cache(app);
        write_save(app);
        break;
    }
}

static void draw_frame(App *app) {
    if (!app->built || !app->have_surface || !app->android->window)
        return;

    // With output scaling the window size and the buffer size intentionally
    // differ, so ANativeWindow_getWidth cannot be compared to the swapchain
    // extent. The activity is landscape-locked; resume/config changes re-apply
    // the geometry in on_cmd.
    if (app->out_scale >= 0.999f) {
        int32_t ww  = ANativeWindow_getWidth(app->android->window);
        int32_t wh  = ANativeWindow_getHeight(app->android->window);
        GpuInfo cur = gpu_info(app->g);
        if (ww > 0 && wh > 0 && ((uint32_t)ww != cur.width || (uint32_t)wh != cur.height)) {
            gpu_resize(app->g, (uint32_t)ww, (uint32_t)wh);
        }
    }

    double t_frame_start = now_s();
    double t_now         = t_frame_start;
    float  raw_dt        = (float)(t_now - app->last_t);
    float  dt            = MU_CLAMP(raw_dt, 0.0f, 0.05f);
    app->last_t          = t_now;
    if (raw_dt > 0.0001f && raw_dt < 0.25f) {
        app->frame_ms[app->frame_ms_idx++ % 120u] = raw_dt * 1000.0f;
        if (app->frame_ms_n < 120u)
            app->frame_ms_n++;
    }
    app->time += dt;
    if (app->card_t > 0.0f)
        app->card_t = fmaxf(0.0f, app->card_t - dt);

    if (app->mode == MODE_PLAY) {
        float raw_tilt       = app->touch_tilt;
        float tilt_in        = (raw_tilt >= 0.0f ? 1.0f : -1.0f) * powf(fabsf(raw_tilt), 0.82f);
        bool  jump_down      = app->touch_hop;
        bool  jump_edge      = jump_down && !app->prev_touch_hop;
        app->prev_touch_hop  = jump_down;
        bool split_pr        = app->touch_split_req;
        app->touch_split_req = false;

        if (app->asleep && (fabsf(tilt_in) > 0.04f || jump_down || split_pr)) {
            app->asleep = false;
            world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 260.0f, 110.0f);
        }
        if (split_pr) {
            const Body *lb = physics_leader(&app->phys);
            if (lb && lb->air > 0.08f && lb->count == 1) {
                physics_dive(&app->phys);
            } else {
                physics_split_all(&app->phys);
                if (!app->phys.ev_split)
                    physics_dive(&app->phys);
            }
            trigger_haptic(app, 0);
        }
        if (jump_edge) {
            if (physics_press_hop(&app->phys)) {
                trigger_haptic(app, 0);
                if (app->phys.ev_fluttered) {
                    Body *lb = physics_leader(&app->phys);
                    if (lb)
                        particles_spawn(&app->parts, lb->cx, lb->cy, 0, 0, 90.0f, 0.38f, 0.72f, 0.96f, 1.0f, 0.85f, 3);
                }
            }
        }
        app->phys.gather = app->touch_gather;

        app->fixed_acc += dt;
        while (app->fixed_acc >= FIXED_DT) {
            float target_tilt = tilt_in * 0.46f;
            float ta          = -2.0f * 28.0f * app->phys.tilt_v - 784.0f * (app->phys.tilt - target_tilt);
            app->phys.tilt_v += ta * FIXED_DT;
            app->phys.tilt += app->phys.tilt_v * FIXED_DT;

            physics_hold_hop(&app->phys, FIXED_DT, jump_down);
            physics_step(&app->phys, FIXED_DT);
            entities_step_fixed(&app->ents, &app->phys, FIXED_DT, app->phys.time);
            cam_spring_step(&app->cam, &app->phys, &app->world, FIXED_DT, 1.0f);
            app->fixed_acc -= FIXED_DT;
        }

        if (app->phys.ev_landed) {
            const Body *lb = physics_leader(&app->phys);
            if (lb && app->phys.ev_land_speed > 280.0f) {
                for (int p = 0; p < 6; p++) {
                    float vx = ((float)(p % 3) - 1.0f) * 110.0f + lb->vx_avg * 0.25f;
                    particles_spawn(&app->parts, lb->cx, lb->cy + lb->R * 0.75f, vx, -85.0f - (float)(p % 2) * 45.0f,
                                    13.0f, 0.42f, 0.98f, 0.94f, 0.84f, 0.75f, 0);
                }
            }
        }
        if (app->phys.ev_merged || app->phys.ev_landed) {
            if (app->phys.ev_merged)
                trigger_haptic(app, 1);
            app->phys.ev_merged = app->phys.ev_landed = false;
        }
        app->phys.ev_jumped = app->phys.ev_fluttered = app->phys.ev_split = false;

        if (app->form != FORM_NONE) {
            app->form_t -= dt;
            if (app->form_t <= 0.0f) {
                app->form   = FORM_NONE;
                app->form_t = 0.0f;
            }
        }
        app->phys.form  = app->form;
        app->phys.morph = MU_CLAMP(app->phys.morph + dt * (app->form != FORM_NONE ? 7.0f : -5.0f), 0.0f, 1.0f);

        entities_step(&app->ents, &app->world, &app->phys, &app->parts, dt, app->time, &app->form, &app->form_t,
                      &app->cam_shake, &app->dawn_boost);

        if (app->ents.ev_seed || app->ents.ev_hurt || app->ents.ev_shrine || app->ents.ev_switch)
            trigger_haptic(app, 1);

        if (app->ents.game_over) {
            write_save(app);
            app->mode = MODE_RESULTS;
        } else {
            app->play_time += dt;
        }

        Body *lead = physics_leader(&app->phys);
        if (lead) {
            double   abs_x = app->world.total_origin_x + (double)lead->cx;
            uint32_t d     = abs_x > 500.0 ? (uint32_t)((abs_x - 500.0) / 48.0) : 0u;
            if (d > app->dist_m)
                app->dist_m = d;

            world_stamp_wake(&app->world, lead->cx, lead->cy, 155.0f + lead->R * 1.4f, 95.0f);

            float cyc       = 0.52f + 0.36f * sinf(app->play_time * 0.09f - 0.8f);
            float want_dawn = MU_CLAMP(cyc + app->dawn_boost + (float)app->ents.combo * 0.03f, 0.14f, 0.98f);
            if (!app->asleep)
                app->dawn += (want_dawn - app->dawn) * (1.0f - expf(-1.2f * dt));
        }
        app->cam_x      = app->cam.x;
        app->cam_y      = app->cam.y;
        app->cam_zoom   = app->cam.zoom;
        app->cam_tilt   = app->cam.tilt;
        app->cam_shake  = fmaxf(0.0f, app->cam_shake - dt * 2.2f);
        app->dawn_boost = fmaxf(0.0f, app->dawn_boost - dt * 0.04f);

        journey_stream_update(app->g, &app->world, &app->phys, &app->ents, &app->parts, &app->blobs, &app->cam,
                              &app->gen, &app->cam_x, &app->cam_y);
        journey_eval_theme_at(&app->world, &app->gen, app->cam_x, &app->world.theme);
        if (app->world.theme.id != app->last_biome) {
            app->last_biome = app->world.theme.id;
            app->card_t     = 3.0f;
        }
    }

    if (gpu_error(app->g)[0]) {
        static bool logged_err = false;
        if (!logged_err) {
            LOGE("gpu_error before frame: %s", gpu_error(app->g));
            logged_err = true;
        }
    }
    double t_sim_end = now_s();
    if (!frame_begin(app->g)) {
        if (gpu_error(app->g)[0])
            LOGE("frame_begin error: %s", gpu_error(app->g));
        return;
    }
    double t_fbeg_end = now_s();

    GpuInfo  info = gpu_info(app->g);
    uint32_t want_rt_w, want_rt_h;
    mobile_scene_size(app, info.width, info.height, &want_rt_w, &want_rt_h);
    if (want_rt_w != app->rt_w || want_rt_h != app->rt_h || app->dyn_dirty) {
        gpu_wait_idle(app->g);
        image_destroy(app->g, app->color_rt);
        image_destroy(app->g, app->bloom_rt);
        app->rt_w      = want_rt_w;
        app->rt_h      = want_rt_h;
        app->dyn_dirty = false;
        app->color_rt  = image_create(app->g, &(ImageDesc){
                                                  .name   = "color",
                                                  .width  = app->rt_w,
                                                  .height = app->rt_h,
                                                  .format = FMT_RGBA8_SRGB,
                                                  .usage  = IMG_ATTACH | IMG_SAMPLED,
                                              });
        app->bloom_rt  = image_create(app->g, &(ImageDesc){
                                                  .name   = "bloom",
                                                  .width  = MU_MAX(app->rt_w >> 2, 1u),
                                                  .height = MU_MAX(app->rt_h >> 2, 1u),
                                                  .mips   = 1u,
                                                  .format = FMT_RGBA8_SRGB,
                                                  .usage  = IMG_ATTACH | IMG_SAMPLED,
                                              });
        rebuild_rt_bind_groups(app);
    }
    world_upload_wake(app->g, &app->world, dt, false);
    double t_wake_end = now_s();

    uint32_t slot = app->frame_idx++ % FRAMES_IN_FLIGHT;
    uint8_t *base = app->frame_ptrs[slot];
    Buffer   fbuf = app->frame_bufs[slot];

    FrameData  *fd = (FrameData *)(base + FD_OFF);
    SpriteRec  *sp = app->sp_scratch;
    SpriteVert *sv = (SpriteVert *)(base + SP_OFF);
    BlobVert   *bv = (BlobVert *)(base + BL_OFF);
    memset(fd, 0, sizeof *fd);

    float base_scale = fminf((float)info.height / DESIGN_H, (float)info.width / MIN_VIEW_W);
    float scale      = base_scale * app->cam_zoom;
    float view_w     = (float)info.width / scale;
    float view_h     = (float)info.height / scale;

    float shake      = app->cam_shake * app->cam_shake * 14.0f;
    fd->cam[0]       = app->cam_x + sinf(app->time * 51.0f) * shake;
    fd->cam[1]       = app->cam_y + cosf(app->time * 43.0f) * shake;
    fd->cam[2]       = scale;
    fd->cam[3]       = app->cam_tilt;
    fd->view[0]      = (float)info.width;
    fd->view[1]      = (float)info.height;
    fd->view[2]      = base_scale;
    fd->view[3]      = 1480.0f;
    fd->state[0]     = app->time;
    fd->state[1]     = app->dawn;
    fd->state[2]     = app->world.theme.aurora;
    fd->state[3]     = app->cam_zoom;
    fd->world_dim[0] = app->world.win_x0;
    fd->world_dim[1] = app->world.W;
    fd->world_dim[2] = app->world.cell;
    fd->world_dim[3] = 1.0f;
    fd->grid_dim[0]  = (float)WORLD_TEX_NX;
    fd->grid_dim[1]  = (float)app->world.ny;
    fd->grid_dim[2]  = 1.0f / scale;
    fd->grid_dim[3]  = 1.0f / base_scale;

    float k  = MU_CLAMP(app->dawn / 0.7f, 0.0f, 1.0f);
    float kt = k * k * (3.0f - 2.0f * k);
    for (int c = 0; c < 3; c++)
        fd->tint_night[c] = lerp_f(app->world.theme.night_tint[c], 1.0f, kt);
    fd->tint_night[3] = 0.032f;
    memcpy(fd->style, app->world.theme.style, sizeof fd->style);

    float hills_rgb[4][3];
    eval_sky(&app->world.theme, app->dawn, fd->sky_top, fd->sky_mid, fd->sky_hor, fd->sky_sun, hills_rgb);
    for (int h = 0; h < 4; h++) {
        fd->hills_base[h][0] = app->world.theme.hills_base[h];
        fd->hills_base[h][1] = app->world.theme.hills_amp[h];
        fd->hills_base[h][2] = app->world.theme.hills_par[h];
        memcpy(fd->hills_f[h], app->world.theme.hills_f[h], 16);
        memcpy(fd->hills_col[h], hills_rgb[h], 12);
        memcpy(fd->dusk[h], app->world.theme.dusk[h], 12);
    }
    fd->hills_base[0][3] = (float)app->world.total_origin_x;
    for (int c = 0; c < 3; c++)
        memcpy(fd->water_col[c], app->world.theme.water_col[c], 12);
    uint32_t wc = 0;
    for (uint32_t wi = 0; wi < app->phys.water_count && wc < 8u; wi++) {
        if (app->phys.waters[wi].x1 < app->cam_x - view_w || app->phys.waters[wi].x0 > app->cam_x + view_w)
            continue;
        fd->waters[wc][0] = app->phys.waters[wi].x0;
        fd->waters[wc][1] = app->phys.waters[wi].x1;
        fd->waters[wc][2] = app->phys.waters[wi].y;
        fd->waters[wc][3] = app->phys.waters[wi].y1;
        wc++;
    }
    fd->water_count = wc;
    uint32_t s0     = (uint32_t)((app->world.chunk_idx + 0u) % WORLD_CHUNKS);
    uint32_t s1     = (uint32_t)((app->world.chunk_idx + 1u) % WORLD_CHUNKS);
    uint32_t s2     = (uint32_t)((app->world.chunk_idx + 2u) % WORLD_CHUNKS);
    uint32_t s3     = (uint32_t)((app->world.chunk_idx + 3u) % WORLD_CHUNKS);
    fd->sdf_id0     = SP_OFF;
    fd->sdf_id1     = BL_OFF;
    fd->pad1        = (app->debug_vis == 1u) ? 1u : 0u;

    uint32_t bv_cnt = 0, face_cnt = 0;
    uint32_t sp_bg0 = 0, sp_bg1 = 0, sp_play0 = 0, sp_play1 = 0, sp_fg0 = 0, sp_fg1 = 0;
    uint32_t sp_uis0 = 0, sp_uis1 = 0, sp_uit0 = 0, sp_uit1 = 0;

    entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 0, sp,
                        &sp_bg1, MAX_SPRITES);
    sp_play0 = sp_bg1;
    sp_play1 = sp_play0;
    entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 1, sp,
                        &sp_play1, MAX_SPRITES);
    float gx = 1500.0f * sinf(app->phys.tilt), gy = 1500.0f * cosf(app->phys.tilt);
    particles_step_and_draw(&app->parts, &app->as, app->mode == MODE_PLAY ? dt : 0.0f, gx, gy, sp, &sp_play1,
                            MAX_SPRITES);

    float alpha = app->fixed_acc / FIXED_DT;
    blobs_update_and_build(&app->blobs, &app->phys, &app->world, &app->as, alpha, app->mode == MODE_PLAY ? dt : 0.0f,
                           app->time, app->form_t, app->asleep, bv, &bv_cnt, MAX_BLOB_VERTS, sp + sp_play1, &face_cnt,
                           MAX_SPRITES - sp_play1);
    sp_fg0 = sp_play1 + face_cnt;
    sp_fg1 = sp_fg0;
    entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 2, sp,
                        &sp_fg1, MAX_SPRITES);

    sp_uis0    = sp_fg1;
    sp_uis1    = sp_uis0;
    float ui_w = (float)info.width, ui_h = (float)info.height;
    float sc_ui = MU_CLAMP(ui_h / 720.0f, 0.7f, 1.8f);

    if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_distance"), 38.0f * sc_ui, 38.0f * sc_ui,
                  26.0f * sc_ui, 1, 1, 1, 0.95f);
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_seed"), 168.0f * sc_ui, 38.0f * sc_ui,
                  24.0f * sc_ui, 1, 1, 1, 0.95f);
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_glimmer"), 256.0f * sc_ui, 38.0f * sc_ui,
                  24.0f * sc_ui, 1, 1, 1, 0.95f);
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_shield"), ui_w - 84.0f * sc_ui, 38.0f * sc_ui,
                  26.0f * sc_ui, app->ents.shield ? 0.65f : 0.45f, app->ents.shield ? 0.98f : 0.45f, 1.0f,
                  app->ents.shield ? 0.95f : 0.35f);

        if (app->mode == MODE_PLAY) {
            const AtlasSprite *sp_glow      = assets_find(&app->as, "soft_glow");
            const Body        *lead         = physics_leader(&app->phys);
            bool               show_flutter = lead && lead->air > 0.14f && lead->air_jumps > 0;
            const AtlasSprite *sp_hop       = assets_find(&app->as, show_flutter ? "icon_flutter" : "icon_hop");
            const AtlasSprite *sp_spl       = assets_find(&app->as, "icon_split");
            const AtlasSprite *sp_gth       = assets_find(&app->as, "icon_gather");
            const AtlasSprite *sp_tlt       = assets_find(&app->as, "icon_tilt");

            float anchor_x = app->pad_active ? app->pad_anchor_x : 155.0f * sc_ui;
            float anchor_y = app->pad_active ? app->pad_anchor_y : (ui_h - 94.0f * sc_ui);
            float knob_x   = anchor_x + app->touch_tilt * 44.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, anchor_x, anchor_y, 175.0f * sc_ui, 0.48f, 0.60f, 0.92f,
                      app->pad_active ? 0.36f : 0.22f);
            ui_sprite_rot(sp, &sp_uis1, MAX_SPRITES, sp_tlt, knob_x, anchor_y, 52.0f * sc_ui, app->touch_tilt * 0.4f,
                          0.95f, 0.96f, 1.0f, app->pad_active ? 0.92f : 0.68f);

            float hop_x = ui_w - 98.0f * sc_ui, hop_y = ui_h - 102.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, hop_x, hop_y, 156.0f * sc_ui, show_flutter ? 0.55f : 1.0f,
                      show_flutter ? 0.94f : 0.85f, show_flutter ? 1.0f : 0.45f, app->touch_hop ? 0.55f : 0.30f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_hop, hop_x, hop_y, 58.0f * sc_ui, 1.0f, 0.96f, 0.88f,
                      app->touch_hop ? 0.98f : 0.78f);

            float gath_x = ui_w - 216.0f * sc_ui, gath_y = ui_h - 86.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, gath_x, gath_y, 102.0f * sc_ui, 0.55f, 0.92f, 0.88f,
                      app->touch_gather ? 0.48f : 0.22f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_gth, gath_x, gath_y, 40.0f * sc_ui, 0.9f, 0.98f, 0.96f,
                      app->touch_gather ? 0.95f : 0.70f);

            float spl_x = ui_w - 186.0f * sc_ui, spl_y = ui_h - 196.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, spl_x, spl_y, 102.0f * sc_ui, 0.72f, 0.68f, 1.0f, 0.22f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_spl, spl_x, spl_y, 40.0f * sc_ui, 0.95f, 0.92f, 1.0f, 0.70f);
        }
    }

    sp_uit0 = sp_uis1;
    sp_uit1 = sp_uit0;
    char hud[128];
    if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
        snprintf(hud, sizeof hud, "%um", app->dist_m);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 62.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.98f, 0.95f,
                0.86f, 0.95f, true);
        snprintf(hud, sizeof hud, "%d", app->ents.got_seeds);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 190.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 1.0f, 0.92f,
                0.72f, 0.95f, true);
        snprintf(hud, sizeof hud, "%d", app->ents.got_glims);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 278.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.80f,
                0.97f, 0.95f, 0.95f, true);

        if (app->ents.combo > 1) {
            snprintf(hud, sizeof hud, "%d   (x%d)", app->ents.score, app->ents.combo);
        } else {
            snprintf(hud, sizeof hud, "%d", app->ents.score);
        }
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, 24.0f * sc_ui, 24.0f * sc_ui, 0, 0.98f, 0.94f,
                0.82f, 0.95f, true);

        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "||", ui_w - 34.0f * sc_ui, 24.0f * sc_ui, 22.0f * sc_ui, 1, 1.0f,
                0.92f, 0.72f, 0.92f, true);

        if (app->debug_vis > 0u) {
            float p50 = 0, p95 = 0, p99 = 0;
            mu_stats_window_pcts(app->frame_ms, app->frame_ms_n, &p50, &p95, &p99);
            const Body              *lb      = physics_leader(&app->phys);
            static const char *const MS_N[7] = {"GND", "ROLL", "AIR", "BNCE", "GLDE", "DIVE", "WATR"};
            const char              *ms      = (lb && (uint32_t)lb->move_state < 7u) ? MS_N[lb->move_state] : "?";
            snprintf(hud, sizeof hud, "%ux%u->%ux%u | %s v=(%.0f,%.0f) | E%u T%.2f | P50 %.1f P95 %.1f P99 %.1f%s",
                     app->rt_w, app->rt_h, info.width, info.height, ms, lb ? lb->vx_avg : 0.0f, lb ? lb->vy_avg : 0.0f,
                     app->gen.active_enc, app->gen.tension, p50, p95, p99, app->debug_vis == 1u ? " | MIP" : "");
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 14.0f * sc_ui, 56.0f * sc_ui, 15.0f * sc_ui, -1, 0.85f,
                    0.98f, 0.92f, 0.94f, true);
        }

        if (app->ents.toast_t > 0.0f) {
            float fade = MU_CLAMP(app->ents.toast_t, 0.0f, 1.0f);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, app->ents.toast, ui_w * 0.5f, 84.0f * sc_ui, 28.0f * sc_ui, 0,
                    1.0f, 0.92f, 0.68f, fade, true);
        } else if (app->card_t > 0.0f) {
            float fade = MU_CLAMP(app->card_t, 0.0f, 1.0f);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, app->world.theme.name, ui_w * 0.5f, 82.0f * sc_ui,
                    38.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, fade, true);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, app->world.theme.subtitle, ui_w * 0.5f, 126.0f * sc_ui,
                    20.0f * sc_ui, 0, 0.88f, 0.84f, 0.96f, fade * 0.85f, true);
        }
        if (app->asleep) {
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Drag Left to Tilt   |   Tap Right to Hop & Mid-Air Flutter",
                    ui_w * 0.5f, ui_h - 90.0f * sc_ui, 19.0f * sc_ui, 0, 0.95f, 0.92f, 0.88f, 0.85f, true);
        }
    }
    if (app->mode == MODE_TITLE) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "DAWNLINGS", ui_w * 0.5f, ui_h * 0.25f, 76.0f * sc_ui, 0, 1.0f,
                0.95f, 0.84f, 0.98f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Endless Nocturne Journey", ui_w * 0.5f, ui_h * 0.40f,
                28.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.92f, true);
        if (app->best_dist_m > 0 || app->best_score > 0) {
            snprintf(hud, sizeof hud, "Best Distance %um   |   High Score %d", app->best_dist_m, app->best_score);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.48f, 20.0f * sc_ui, 0, 0.92f, 0.90f,
                    0.96f, 0.88f, true);
        }
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Anywhere to Begin Endless Journey", ui_w * 0.5f, ui_h * 0.60f,
                26.0f * sc_ui, 0, 1.0f, 0.86f, 0.58f, 0.80f + 0.2f * sinf(app->time * 3.5f), true);
    } else if (app->mode == MODE_PAUSED) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "PAUSED", ui_w * 0.5f, ui_h * 0.28f, 54.0f * sc_ui, 0, 1.0f, 0.96f,
                0.88f, 0.98f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Top Half to Resume", ui_w * 0.5f, ui_h * 0.44f, 24.0f * sc_ui,
                0, 0.92f, 0.92f, 0.98f, 0.92f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Bottom Half for New Endless World", ui_w * 0.5f, ui_h * 0.60f,
                24.0f * sc_ui, 0, 0.85f, 0.94f, 1.0f, 0.92f, true);
    } else if (app->mode == MODE_RESULTS) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "LANTERN EXTINGUISHED", ui_w * 0.5f, ui_h * 0.28f, 48.0f * sc_ui,
                0, 1.0f, 0.88f, 0.72f, 0.98f, true);
        snprintf(hud, sizeof hud, "Distance %um   |   Score %d", app->dist_m, app->ents.score);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.44f, 26.0f * sc_ui, 0, 0.98f, 0.96f,
                0.92f, 0.95f, true);
        snprintf(hud, sizeof hud, "Best %um   |   High Score %d", app->best_dist_m, app->best_score);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.52f, 22.0f * sc_ui, 0, 0.86f, 0.94f,
                0.98f, 0.90f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Anywhere for New Endless Journey", ui_w * 0.5f, ui_h * 0.66f,
                24.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.94f, true);
    }

    for (uint32_t si = 0; si < sp_uit1; si++) {
        SpriteRec   r  = sp[si];
        float       cs = cosf(r.anchor_rot[2]), sn = sinf(r.anchor_rot[2]);
        SpriteVert *dst = sv + si * 4u;
        for (uint32_t c = 0; c < 4u; c++) {
            float cx = (c & 1u) ? 1.0f : 0.0f;
            float cy = (c & 2u) ? 1.0f : 0.0f;
            float lx = (cx - r.anchor_rot[0]) * r.pos_size[2];
            float ly = (cy - r.anchor_rot[1]) * r.pos_size[3];
            lx += r.anchor_rot[3] * (-ly);
            dst[c].world_uv[0] = r.pos_size[0] + cs * lx - sn * ly;
            dst[c].world_uv[1] = r.pos_size[1] + sn * lx + cs * ly;
            dst[c].world_uv[2] = r.uv[0] + (r.uv[2] - r.uv[0]) * cx;
            dst[c].world_uv[3] = r.uv[1] + (r.uv[3] - r.uv[1]) * cy;
            memcpy(dst[c].color, r.color, 16);
            memcpy(dst[c].fx, r.fx, 16);
        }
    }

    Range sp_vtx   = RANGE_AT(fbuf, SP_OFF, MU_MAX(sp_uit1, 1u) * 4u * sizeof(SpriteVert));
    Range bl_vtx   = RANGE_AT(fbuf, BL_OFF, MU_MAX(bv_cnt, 1u) * sizeof(BlobVert));
    Range qidx_rng = RANGE_AT(app->quad_idx_buf, 0, MAX_SPRITES * 6u * sizeof(uint16_t));

    if (!app->bg_scene_ready || app->bg_chunks[0] != s0 || app->bg_chunks[1] != s1 || app->bg_chunks[2] != s2 ||
        app->bg_chunks[3] != s3) {
        rebuild_scene_bind_groups(app, s0, s1, s2, s3);
    }

    typedef struct ALIGNAS(16) MobilePush {
        float    extra[4];
        float    cam[4];
        float    view[4];
        uint32_t u0, u1, u2, u3;
    } MobilePush;

    MobilePush base_mp = {
        .cam  = {fd->cam[0], fd->cam[1], fd->cam[2], fd->cam[3]},
        .view = {fd->view[0], fd->view[1], fd->view[2], app->cam_zoom},
    };

    double t_prep_end = now_s();
    fg_begin(app->fg);
    FgImage  fg_col   = fg_import(app->fg, app->color_rt);
    FgImage  fg_bloom = fg_import(app->fg, app->bloom_rt);
    FgImage  fg_paper = fg_import(app->fg, app->as.paper_img);
    FgImage  fg_marks = fg_import(app->fg, app->as.marks_img);
    FgImage  fg_atlas = fg_import(app->fg, app->as.atlas_img);
    FgImage  fg_font  = fg_import(app->fg, app->as.font_img);
    FgImage  fg_pal   = fg_import(app->fg, app->world.pal_tex);
    FgImage  fg_sdf0  = fg_import(app->fg, app->world.sdf_chunks[s0]);
    FgImage  fg_sdf1  = fg_import(app->fg, app->world.sdf_chunks[s1]);
    FgImage  fg_sdf2  = fg_import(app->fg, app->world.sdf_chunks[s2]);
    FgImage  fg_sdf3  = fg_import(app->fg, app->world.sdf_chunks[s3]);
    FgBuffer fg_fbuf  = fg_buf(app->fg, fbuf);
    FgBuffer fg_qidx  = fg_buf(app->fg, app->quad_idx_buf);
    FgImage  fg_swap  = fg_swapchain(app->fg, frame_image(app->g));

    // ---- PASS 1: SCENE ----
    FG_PASS(app->fg, p, .name = "scene", .pipe = app->pipe_sky, .colors = {rt_clear(fg_col, 0, 0, 0, 1)},
            .images  = {tex(fg_sdf0), tex(fg_sdf1), tex(fg_sdf2), tex(fg_sdf3), tex(fg_pal), tex(fg_paper),
                        tex(fg_marks), tex(fg_atlas)},
            .buffers = {ubo_stages(fg_fbuf, STAGE_FRAGMENT),
                        {.buffer = fg_fbuf, .access = FG_READ_VERTEX, .stages = STAGE_VERTEX_INPUT},
                        {.buffer = fg_qidx, .access = FG_READ_INDEX, .stages = STAGE_VERTEX_INPUT}}) {
        BindGroup bg_marks = app->bg_scene_marks[slot];
        BindGroup bg_atlas = app->bg_scene_atlas[slot];

        fg_bind_group(p, bg_marks, 0u);
        draw_push(p, base_mp, 3, 1);

        bind_pipe(p, app->pipe_back);
        draw_push(p, base_mp, 3, 1);

        if (sp_bg1 > sp_bg0 || sp_play1 > sp_play0 || face_cnt > 0 || sp_fg1 > sp_fg0)
            bind_index_buffer(p, qidx_rng, INDEX_U16);

        bool atlas_bound = false;
        if (sp_bg1 > sp_bg0 || sp_play1 > sp_play0 || face_cnt > 0) {
            fg_bind_group(p, bg_atlas, 0u);
            atlas_bound = true;
        }

        bool sp_vtx_bound = false;
        if (sp_bg1 > sp_bg0) {
            MobilePush p_bg = base_mp;
            p_bg.extra[0]   = 0.55f;
            bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
            sp_vtx_bound = true;
            bind_pipe(p, app->pipe_sprite);
            draw_indexed(p, BYTE_SPAN(p_bg), (sp_bg1 - sp_bg0) * 6u, 1u, sp_bg0 * 6u, 0);
        }

        if (sp_play1 > sp_play0) {
            MobilePush p_pl = base_mp;
            p_pl.extra[0]   = 1.0f;
            if (!sp_vtx_bound) {
                bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
                sp_vtx_bound = true;
            }
            bind_pipe(p, app->pipe_sprite);
            draw_indexed(p, BYTE_SPAN(p_pl), (sp_play1 - sp_play0) * 6u, 1u, sp_play0 * 6u, 0);
        }

        if (bv_cnt > 0) {
            bind_vertex_buffers(p, bl_vtx, RANGE_NIL);
            sp_vtx_bound = false;
            bind_pipe(p, app->pipe_blob);
            draw_push(p, base_mp, bv_cnt, 1);
        }

        if (face_cnt > 0) {
            MobilePush p_fc = base_mp;
            p_fc.extra[0]   = 1.0f;
            if (!sp_vtx_bound) {
                bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
                sp_vtx_bound = true;
            }
            bind_pipe(p, app->pipe_sprite);
            draw_indexed(p, BYTE_SPAN(p_fc), face_cnt * 6u, 1u, sp_play1 * 6u, 0);
        }

        if (wc > 0) {
            bind_pipe(p, app->pipe_water);
            draw_push(p, base_mp, 3, 1);
        }

        if (atlas_bound)
            fg_bind_group(p, bg_marks, 0u);
        bind_pipe(p, app->pipe_terrain);
        draw_push(p, base_mp, 3, 1);

        if (sp_fg1 > sp_fg0) {
            MobilePush p_fg = base_mp;
            p_fg.extra[0]   = 1.28f;
            fg_bind_group(p, bg_atlas, 0u);
            if (!sp_vtx_bound)
                bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
            bind_pipe(p, app->pipe_sprite);
            draw_indexed(p, BYTE_SPAN(p_fg), (sp_fg1 - sp_fg0) * 6u, 1u, sp_fg0 * 6u, 0);
        }
    }

    // ---- PASS 2: QUARTER-RES BLOOM PREFILTER ----
    MobilePush bp = base_mp;
    bp.extra[0]   = 1.0f / (float)app->rt_w;
    bp.extra[1]   = 1.0f / (float)app->rt_h;
    bp.extra[2]   = 0.80f;
    bp.extra[3]   = 0.35f;
    FG_PASS(app->fg, p, .name = "bloom_pre", .pipe = app->pipe_prefilter, .colors = {rt_clear(fg_bloom, 0, 0, 0, 1)},
            .images = {tex(fg_col)}) {
        fg_bind_group(p, app->bg_bloom_pre, 0u);
        draw_push(p, bp, 3, 1);
    }

    // ---- PASS 3: COMPOSITE + UI OVERLAY ----
    Format     ffmt    = frame_format(app->g);
    uint32_t   is_srgb = (ffmt == FMT_RGBA8_SRGB || ffmt == FMT_BGRA8_SRGB) ? 1u : 0u;
    float      bw_inv  = 1.5f / (float)MU_MAX(app->rt_w >> 2, 1u);
    float      bh_inv  = 1.5f / (float)MU_MAX(app->rt_h >> 2, 1u);
    MobilePush cp      = base_mp;
    cp.extra[0]        = 0.30f;
    cp.extra[1]        = bw_inv;
    cp.extra[2]        = bh_inv;
    cp.extra[3]        = 0.0f;
    cp.u2              = is_srgb;
    FG_PASS(app->fg, p, .name = "composite", .pipe = app->pipe_comp, .colors = {rt_write(fg_swap)},
            .images  = {tex(fg_col), tex(fg_bloom), tex(fg_atlas), tex(fg_font)},
            .buffers = {ubo_stages(fg_fbuf, STAGE_FRAGMENT),
                        {.buffer = fg_fbuf, .access = FG_READ_VERTEX, .stages = STAGE_VERTEX_INPUT},
                        {.buffer = fg_qidx, .access = FG_READ_INDEX, .stages = STAGE_VERTEX_INPUT}}) {
        fg_bind_group(p, app->bg_comp[slot], 0u);
        draw_push(p, cp, 3, 1);

        if (sp_uis1 > sp_uis0 || sp_uit1 > sp_uit0) {
            bind_pipe(p, app->pipe_sprite_comp);
            bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
            bind_index_buffer(p, qidx_rng, INDEX_U16);
        }
        if (sp_uis1 > sp_uis0) {
            MobilePush up = base_mp;
            up.u0         = 1u;
            up.u1         = 0u;
            fg_bind_group(p, app->bg_ui_atlas[slot], 0u);
            draw_indexed(p, BYTE_SPAN(up), (sp_uis1 - sp_uis0) * 6u, 1u, sp_uis0 * 6u, 0);
        }
        if (sp_uit1 > sp_uit0) {
            MobilePush up = base_mp;
            up.u0         = 1u;
            up.u1         = 1u;
            fg_bind_group(p, app->bg_ui_font[slot], 0u);
            draw_indexed(p, BYTE_SPAN(up), (sp_uit1 - sp_uit0) * 6u, 1u, sp_uit0 * 6u, 0);
        }
    }

    double  t_rec_end = now_s();
    FgStats fgs       = {0};
    fg_execute(app->fg, &fgs);
    double t_exec_end = now_s();
#ifdef DAWN_PROFILE
    if (app->frame_idx == 100u || app->frame_idx == 240u) {
        gpu_wait_idle(app->g);
        double d_sky, d_back, d_sp, d_blb, d_wat, d_terr, d_pre, d_cmp;
        double ts;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_sky", .pipe = app->pipe_sky,
                .colors  = {rt_clear(fg_import(app->fg, app->color_rt), 0, 0, 0, 1)},
                .images  = {tex(fg_import(app->fg, app->world.sdf_chunks[s0])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s1])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s2])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s3])),
                            tex(fg_import(app->fg, app->as.paper_img))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT)}) {
            fg_bind_group(p, app->bg_scene_marks[slot], 0u);
            draw_push(p, base_mp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_sky = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_back", .pipe = app->pipe_back,
                .colors  = {rt_load(fg_import(app->fg, app->color_rt))},
                .images  = {tex(fg_import(app->fg, app->world.sdf_chunks[s0])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s1])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s2])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s3])),
                            tex(fg_import(app->fg, app->as.paper_img)), tex(fg_import(app->fg, app->world.pal_tex))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT)}) {
            fg_bind_group(p, app->bg_scene_marks[slot], 0u);
            draw_push(p, base_mp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_back = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_sp", .pipe = app->pipe_sprite,
                .colors  = {rt_load(fg_import(app->fg, app->color_rt))},
                .images  = {tex(fg_import(app->fg, app->as.atlas_img))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT),
                            {.buffer = fg_buf(app->fg, fbuf), .access = FG_READ_VERTEX, .stages = STAGE_VERTEX_INPUT},
                            {.buffer = fg_buf(app->fg, app->quad_idx_buf),
                             .access = FG_READ_INDEX,
                             .stages = STAGE_VERTEX_INPUT}}) {
            fg_bind_group(p, app->bg_scene_atlas[slot], 0u);
            bind_vertex_buffers(p, sp_vtx, RANGE_NIL);
            bind_index_buffer(p, qidx_rng, INDEX_U16);
            if (sp_fg1 > 0) {
                MobilePush mp_sp = base_mp;
                mp_sp.extra[0]   = 1.0f;
                draw_indexed(p, BYTE_SPAN(mp_sp), sp_fg1 * 6u, 1u, 0, 0);
            }
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_sp = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(
            app->fg, p, .name = "t_blb", .pipe = app->pipe_blob, .colors = {rt_load(fg_import(app->fg, app->color_rt))},
            .images  = {tex(fg_import(app->fg, app->as.paper_img))},
            .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT),
                        {.buffer = fg_buf(app->fg, fbuf), .access = FG_READ_VERTEX, .stages = STAGE_VERTEX_INPUT}}) {
            fg_bind_group(p, app->bg_scene_marks[slot], 0u);
            bind_vertex_buffers(p, bl_vtx, RANGE_NIL);
            if (bv_cnt > 0)
                draw_push(p, base_mp, bv_cnt, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_blb = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_wat", .pipe = app->pipe_water,
                .colors  = {rt_load(fg_import(app->fg, app->color_rt))},
                .images  = {tex(fg_import(app->fg, app->world.sdf_chunks[s0])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s1])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s2])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s3])),
                            tex(fg_import(app->fg, app->as.paper_img))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT)}) {
            fg_bind_group(p, app->bg_scene_marks[slot], 0u);
            draw_push(p, base_mp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_wat = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_terr", .pipe = app->pipe_terrain,
                .colors  = {rt_load(fg_import(app->fg, app->color_rt))},
                .images  = {tex(fg_import(app->fg, app->world.sdf_chunks[s0])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s1])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s2])),
                            tex(fg_import(app->fg, app->world.sdf_chunks[s3])),
                            tex(fg_import(app->fg, app->world.pal_tex)), tex(fg_import(app->fg, app->as.paper_img)),
                            tex(fg_import(app->fg, app->as.marks_img))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT)}) {
            fg_bind_group(p, app->bg_scene_marks[slot], 0u);
            draw_push(p, base_mp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_terr = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_pre", .pipe = app->pipe_prefilter,
                .colors = {rt_clear(fg_import(app->fg, app->bloom_rt), 0, 0, 0, 1)},
                .images = {tex(fg_import(app->fg, app->color_rt))}) {
            fg_bind_group(p, app->bg_bloom_pre, 0u);
            draw_push(p, bp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_pre = (now_s() - ts) * 1000.0;

        ts = now_s();
        fg_begin(app->fg);
        FG_PASS(app->fg, p, .name = "t_cmp", .pipe = app->pipe_comp,
                .colors  = {rt_write(fg_swapchain(app->fg, frame_image(app->g)))},
                .images  = {tex(fg_import(app->fg, app->color_rt)), tex(fg_import(app->fg, app->bloom_rt))},
                .buffers = {ubo_stages(fg_buf(app->fg, fbuf), STAGE_FRAGMENT)}) {
            fg_bind_group(p, app->bg_comp[slot], 0u);
            draw_push(p, cp, 3, 1);
        }
        fg_execute(app->fg, NULL);
        gpu_wait_idle(app->g);
        d_cmp = (now_s() - ts) * 1000.0;

        LOGI("LAYER_GPU(ms, submit+wait) f=%u rt=%ux%u swap=%ux%u | sky=%.2f back=%.2f sp(%u)=%.2f blob(%u)=%.2f "
             "wat(wc=%u)=%.2f terr=%.2f pre=%.2f cmp=%.2f | SUM=%.2f",
             app->frame_idx, app->rt_w, app->rt_h, info.width, info.height, d_sky, d_back, sp_fg1, d_sp, bv_cnt, d_blb,
             wc, d_wat, d_terr, d_pre, d_cmp, d_sky + d_back + d_sp + d_blb + d_wat + d_terr + d_pre + d_cmp);
    }
#endif
    frame_end(app->g);
    double t_fend_end = now_s();

    // ---- adaptive scene resolution ----
    // This GPU exposes no queue timestamps, so the frame-time distribution is
    // the signal. Under FIFO vsync a steady 60 Hz sits at ~16.7 ms; missing
    // presents shows up as p50/p95 well above that.
    if (app->mode == MODE_PLAY && ++app->dyn_count >= MOBILE_DYN_WINDOW) {
        app->dyn_count = 0;
        float p50 = 0, p95 = 0, p99 = 0;
        mu_stats_window_pcts(app->frame_ms, app->frame_ms_n, &p50, &p95, &p99);
        if (p50 > 0.0f) {
            float s = app->scene_scale;
            // p50 above one vsync interval means persistent missed presents.
            // Real misses quantize to ~33 ms, so only a high p95 signals them;
            // 19-22 ms is ordinary scheduling jitter and chunk-stream hitches.
            if (p50 > 18.0f)
                s = fmaxf(MOBILE_SCENE_MIN, s - 0.10f);
            else if (p95 > 26.0f)
                s = fmaxf(MOBILE_SCENE_MIN, s - 0.05f);
            else if (p50 < 17.2f && p95 < 24.0f && s < MOBILE_SCENE_MAX)
                s = fminf(MOBILE_SCENE_MAX, s + 0.02f);
            if (fabsf(s - app->scene_scale) > 0.001f) {
                app->scene_scale = s;
                app->dyn_dirty   = true;
            }
        }
    }
#ifdef DAWN_PROFILE
    {
        static double   acc_sim, acc_fbeg, acc_wake, acc_prep, acc_rec, acc_exec, acc_fend;
        static uint32_t acc_n;
        acc_sim += (t_sim_end - t_frame_start) * 1000.0;
        acc_fbeg += (t_fbeg_end - t_sim_end) * 1000.0;
        acc_wake += (t_wake_end - t_fbeg_end) * 1000.0;
        acc_prep += (t_prep_end - t_wake_end) * 1000.0;
        acc_rec += (t_rec_end - t_prep_end) * 1000.0;
        acc_exec += (t_exec_end - t_rec_end) * 1000.0;
        acc_fend += (t_fend_end - t_exec_end) * 1000.0;
        acc_n++;

        if ((app->frame_idx % 30u) == 0u && acc_n > 0u) {
            float p50 = 0, p95 = 0, p99 = 0;
            mu_stats_window_pcts(app->frame_ms, app->frame_ms_n, &p50, &p95, &p99);
            float mean = 0.0f;
            for (uint32_t i = 0; i < app->frame_ms_n; ++i)
                mean += app->frame_ms[i];
            if (app->frame_ms_n)
                mean /= (float)app->frame_ms_n;
            FrameStats fs       = gpu_stats(app->g);
            double     d        = (double)acc_n;
            double     cpu_work = (acc_sim + acc_wake + acc_prep + acc_rec + acc_exec) / d;
            LOGI("PERF f=%u rt=%ux%u->%ux%u | P50=%.1fms P95=%.1f P99=%.1f | mean=%.1fms (%.1ffps) | scene=%.2f "
                 "out=%.2f | cpu_work=%.2fms",
                 app->frame_idx, app->rt_w, app->rt_h, info.width, info.height, p50, p95, p99, mean,
                 mean > 0.01f ? 1000.0f / mean : 0.0f, app->scene_scale, app->out_scale, cpu_work);
            LOGI("  CPU(avg %u): sim=%.2f fbeg=%.2f wake=%.2f prep=%.2f rec=%.2f exec=%.2f fend=%.2f ms", acc_n,
                 acc_sim / d, acc_fbeg / d, acc_wake / d, acc_prep / d, acc_rec / d, acc_exec / d, acc_fend / d);
            LOGI("  FG/GPU: draws=%u binds=%u bars=%u splits=%u/%u waits(f=%llu acq=%llu pres=%llu) | fg(waves=%u "
                 "merged=%u ibar=%u bbar=%u hit=%d) | sp=%u bv=%u",
                 fs.draw_calls, fs.pipeline_binds, fs.barriers_emitted, fs.pass_splits, fs.split_pass_count,
                 (unsigned long long)fs.waits.frame_fence_calls, (unsigned long long)fs.waits.acquire_calls,
                 (unsigned long long)fs.waits.present_calls, fgs.waves, fgs.subpasses_merged, fgs.image_barriers,
                 fgs.buffer_barriers, fgs.plan_cache_hit ? 1 : 0, sp_uit1, bv_cnt);
            acc_sim = acc_fbeg = acc_wake = acc_prep = acc_rec = acc_exec = acc_fend = 0.0;
            acc_n                                                                    = 0;
        }
    }
#else
    (void)t_sim_end;
    (void)t_fbeg_end;
    (void)t_wake_end;
    (void)t_prep_end;
    (void)t_rec_end;
    (void)t_exec_end;
    (void)t_fend_end;
    (void)fgs;
#endif
    if (gpu_error(app->g)[0]) {
        static bool logged_post = false;
        if (!logged_post) {
            LOGE("gpu_error after frame: %s", gpu_error(app->g));
            logged_post = true;
        }
    }
}

void android_main(struct android_app *android) {
    App *app              = calloc(1, sizeof *app);
    app->android          = android;
    android->userData     = app;
    android->onAppCmd     = on_cmd;
    android->onInputEvent = on_input;

    while (!android->destroyRequested) {
        int                         events;
        struct android_poll_source *src;
        int                         wait_ms = (app->built && app->have_surface && android->window) ? 0 : 16;
        while (ALooper_pollOnce(wait_ms, NULL, &events, (void **)&src) >= 0) {
            if (src)
                src->process(android, src);
            if (android->destroyRequested)
                goto done;
            wait_ms = 0;
        }
        draw_frame(app);
    }
done:
    if (app->g) {
        gpu_wait_idle(app->g);
        if (!app->pipe_saved)
            save_pipe_cache(app);
        write_save(app);
        world_free(app->g, &app->world);
        for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++)
            buffer_destroy(app->g, app->frame_bufs[i]);
        fg_destroy(app->fg);
        gpu_destroy(app->g);
    }
    free(app);
}
#endif
