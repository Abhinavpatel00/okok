#include "dawn.h"

#include "platform.h"
#include "mu/mu_easing.h"
#include "mu/mu_input.h"
#include "mu/mu_macros.h"
#include "mu/mu_time.h"
#include "stb_image_write.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIXED_DT     (1.0f / 240.0f)
#define BLOOM_LEVELS 4
#define DESIGN_H     720.0f
#define MIN_VIEW_W   980.0f

typedef enum ScreenMode {
    MODE_TITLE = 0,
    MODE_PLAY,
    MODE_PAUSED,
    MODE_RESULTS
} ScreenMode;

typedef struct App {
    Gpu      *g;
    Platform *plat;
    Assets    as;
    World     world;
    Physics   phys;
    Entities  ents;
    Blobs     blobs;
    ParticlePool parts;

    Image   color_rt, bloom_rt, shot_rt;
    Sampler samp_lin, samp_near, samp_mir;

    Pipe pipe_sky, pipe_back, pipe_terrain, pipe_water;
    Pipe pipe_sprite, pipe_blob;
    Pipe pipe_prefilter, pipe_down, pipe_up, pipe_comp;

    DrawState st_opaque, st_premul, st_add;

    ScreenMode mode;
    LevelId    level_id;
    bool       asleep;
    bool       finished;
    float      dawn;
    float      dawn_boost;
    float      time;
    float      play_time;
    float      finish_t;
    float      card_t;
    float      fixed_acc;

    FormKind   form;
    float      form_t;
    float      cam_x, cam_y, cam_zoom, cam_tilt, view_tilt, view_tilt_v;
    float      cam_shake;
} App;

static float lerp_f(float a, float b, float t) { return a + (b - a) * t; }
static float smooth01(float a, float b, float x) {
    float t = MU_CLAMP((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static void eval_sky(const LevelTheme *th, float dawn, float out_top[3], float out_mid[3],
                     float out_hor[3], float out_sun[3], float out_hills[4][3]) {
    const SkyStop *A = dawn < 0.5f ? &th->sky_night : &th->sky_rise;
    const SkyStop *B = dawn < 0.5f ? &th->sky_rise  : &th->sky_day;
    float t = dawn < 0.5f ? dawn * 2.0f : (dawn - 0.5f) * 2.0f;
    t = t * t * (3.0f - 2.0f * t);
    for (int c = 0; c < 3; c++) {
        out_top[c] = lerp_f(A->top[c], B->top[c], t);
        out_mid[c] = lerp_f(A->mid[c], B->mid[c], t);
        out_hor[c] = lerp_f(A->hor[c], B->hor[c], t);
        out_sun[c] = lerp_f(A->sun[c], B->sun[c], t);
        for (int h = 0; h < 4; h++) out_hills[h][c] = lerp_f(A->hills[h][c], B->hills[h][c], t);
    }
}

static void ui_text(const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt,
                    const char *txt, float x, float y, float px_h, int align,
                    float r, float g, float b, float a) {
    float scale = px_h / fmaxf(as->font_size, 1.0f);
    float total_w = 0.0f;
    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < MAX_GLYPHS && as->glyphs[c].valid) total_w += as->glyphs[c].adv * scale;
    }
    float cx = x;
    if (align == 0) cx -= total_w * 0.5f;
    else if (align > 0) cx -= total_w;

    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c >= MAX_GLYPHS || !as->glyphs[c].valid) continue;
        const GlyphInfo *gi = &as->glyphs[c];
        if (*cnt < max_cnt && c != ' ') {
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = { cx + gi->bx * scale, y + gi->by * scale, gi->w * scale, gi->h * scale },
                .anchor_rot = { 0.0f, 0.0f, 0.0f, 0.0f },
                .uv         = { gi->u0, gi->v0, gi->u1, gi->v1 },
                .color      = { r, g, b, a },
                .fx         = { 2.0f, 0.0f, 0.0f, (float)as->font_img.index }, /* patched below with image_sampled_id */
            };
        }
        cx += gi->adv * scale;
    }
}

static void ui_text_id(Gpu *gpu, const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt,
                       const char *txt, float x, float y, float px_h, int align,
                       float r, float g, float b, float a, bool shadow) {
    uint32_t ftex = image_sampled_id(gpu, as->font_img);
    if (shadow) {
        uint32_t before = *cnt;
        ui_text(as, out, cnt, max_cnt, txt, x + 2.0f, y + 2.5f, px_h, align, 0.05f, 0.02f, 0.10f, a * 0.65f);
        for (uint32_t i = before; i < *cnt; i++) out[i].fx[3] = (float)ftex;
    }
    uint32_t before = *cnt;
    ui_text(as, out, cnt, max_cnt, txt, x, y, px_h, align, r, g, b, a);
    for (uint32_t i = before; i < *cnt; i++) out[i].fx[3] = (float)ftex;
}

static void ui_sprite(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt,
                      const AtlasSprite *sp, float x, float y, float h_px,
                      float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp) return;
    float sc = h_px / fmaxf(sp->h, 1.0f);
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = { x, y, sp->w * sc, sp->h * sc },
        .anchor_rot = { sp->ax, sp->ay, 0.0f, 0.0f },
        .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
        .color      = { r, g, b, a },
        .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
    };
}

static void load_chapter(App *app, LevelId id, float initial_dawn) {
    if (app->world.wall) {
        gpu_wait_idle(app->g);
        world_free(app->g, &app->world);
    }
    app->level_id = id;
    level_build(id, &app->world, &app->phys, &app->ents);
    world_finalize(app->g, &app->world);
    blobs_init(&app->blobs);
    memset(&app->parts, 0, sizeof app->parts);
    mu_pcg32_init(&app->parts.rng, 0x77112233ULL + (uint64_t)id, 19u);

    app->cam_x = app->ents.start_x;
    app->cam_y = app->ents.start_y - 70.0f;
    app->cam_zoom = 1.0f;
    app->cam_tilt = 0.0f;
    app->view_tilt = 0.0f;
    app->view_tilt_v = 0.0f;
    app->cam_shake = 0.0f;
    app->asleep = initial_dawn <= 0.01f;
    app->finished = false;
    app->dawn = initial_dawn;
    app->dawn_boost = 0.0f;
    app->play_time = 0.0f;
    app->finish_t = 0.0f;
    app->card_t = 3.2f;
    app->form = FORM_NONE;
    app->form_t = 0.0f;
    if (initial_dawn > 0.2f) {
        world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 650.0f, 180.0f);
    }
}

int main(int argc, char **argv) {
    uint32_t width = 1280, height = 720, frame_limit = 0;
    const char *shot_path = NULL;
    int start_level = 0;
    float start_dawn = 0.0f;
    float override_cam_x = -1.0f;
    bool force_title = false;
    int validate = 1;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--shot") && i + 1 < argc) shot_path = argv[++i];
        else if (!strcmp(argv[i], "--width") && i + 1 < argc) width = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--height") && i + 1 < argc) height = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frame_limit = (uint32_t)atoi(argv[++i]);
        else if (!strcmp(argv[i], "--level") && i + 1 < argc) start_level = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--dawn") && i + 1 < argc) start_dawn = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--cam-x") && i + 1 < argc) override_cam_x = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--title")) force_title = true;
        else if (!strcmp(argv[i], "--validate") && i + 1 < argc) validate = atoi(argv[++i]);
    }
    if (!frame_limit) frame_limit = shot_path ? 12u : UINT32_MAX;
    start_level = MU_CLAMP(start_level, 0, (int)LEVEL_COUNT - 1);

    App *app = calloc(1, sizeof *app);
    app->g = gpu_create(&(GpuDesc){
        .name              = "dawnlings",
        .width             = width,
        .height            = height,
        .enable_validation = validate != 0,
        .vsync             = !shot_path,
    });
    app->plat = platform_create(&(PlatformDesc){
        .title    = "Dawnlings",
        .width    = width,
        .height   = height,
        .headless = shot_path != NULL,
    });
    if (!shot_path && !gpu_set_surface(app->g, platform_create_surface(app->plat, gpu_raw_instance(app->g)))) {
        fprintf(stderr, "dawnlings: failed to bind surface (%s)\n", gpu_error(app->g));
        return 1;
    }

    assets_load(app->g, &app->as);

    app->samp_lin  = sampler_linear_clamp(app->g);
    app->samp_near = sampler_nearest_clamp(app->g);
    app->samp_mir  = sampler_linear_repeat(app->g);

    app->color_rt = image_create(app->g, &(ImageDesc){
        .name = "color", .format = FMT_RGBA16F,
        .usage = IMG_ATTACH | IMG_SAMPLED | IMG_XFER_SRC,
    });
    app->bloom_rt = image_create(app->g, &(ImageDesc){
        .name = "bloom", .frame_shift = 1, .mips = BLOOM_LEVELS,
        .format = FMT_RGBA16F, .usage = IMG_ATTACH | IMG_SAMPLED,
    });
    app->shot_rt = image_create(app->g, &(ImageDesc){
        .name = "shot", .format = FMT_RGBA8_UNORM,
        .usage = IMG_ATTACH | IMG_XFER_SRC,
    });

    ShaderId vs_scr   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "vs_screen", .stage = STAGE_VERTEX });
    ShaderId fs_sky   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_sky", .stage = STAGE_FRAGMENT });
    ShaderId fs_back  = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_back", .stage = STAGE_FRAGMENT });
    ShaderId fs_terr  = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_terrain", .stage = STAGE_FRAGMENT });
    ShaderId fs_wat   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_water", .stage = STAGE_FRAGMENT });
    ShaderId vs_spr   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "vs_sprite", .stage = STAGE_VERTEX });
    ShaderId fs_spr   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_sprite", .stage = STAGE_FRAGMENT });
    ShaderId vs_blb   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "vs_blob", .stage = STAGE_VERTEX });
    ShaderId fs_blb   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_blob", .stage = STAGE_FRAGMENT });
    ShaderId fs_pre   = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_bloom_prefilter", .stage = STAGE_FRAGMENT });
    ShaderId fs_down  = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_bloom_down", .stage = STAGE_FRAGMENT });
    ShaderId fs_up    = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_bloom_up", .stage = STAGE_FRAGMENT });
    ShaderId fs_comp  = shader_load(app->g, &(ShaderDesc){ .path = "shaders/dawn.slang", .entry = "fs_composite", .stage = STAGE_FRAGMENT });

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

    app->st_opaque = draw_state_opaque(SC_1, CULL_NONE);
    app->st_opaque.depth_compare = CMP_NONE; app->st_opaque.depth_write = 0;
    app->st_premul = app->st_opaque; app->st_premul.blend = BLEND_PREMUL;
    app->st_add    = app->st_opaque; app->st_add.blend = BLEND_ADD;

    load_chapter(app, (LevelId)start_level, start_dawn);
    if (override_cam_x > 0.0f) {
        float cy = world_height_at(&app->world, override_cam_x) - 34.0f;
        app->phys.body_count = 0;
        physics_add(&app->phys, 1, override_cam_x, cy, 0.0f, 0.0f, 1.0f);
        world_stamp_wake(&app->world, override_cam_x, cy, 320.0f, 140.0f);
        app->cam_x = override_cam_x; app->cam_y = cy - 40.0f;
        app->asleep = false;
    }
    app->mode = (shot_path && !force_title) ? MODE_PLAY : MODE_TITLE;
    if (shot_path && start_dawn > 0.0f && !force_title) app->asleep = false;

    const MuInputState *inp = platform_input(app->plat);
    uint8_t *shot_pixels = NULL;
    uint32_t frame = 0;

    while (frame < frame_limit && platform_poll(app->plat)) {
        if (mu_input_key_pressed(inp, MU_KEY_ESCAPE)) {
            if (app->mode == MODE_PLAY) app->mode = MODE_PAUSED;
            else if (app->mode == MODE_PAUSED) app->mode = MODE_PLAY;
            else if (app->mode == MODE_TITLE) break;
            else app->mode = MODE_TITLE;
        }

        if (app->mode == MODE_TITLE &&
            (mu_input_key_pressed(inp, MU_KEY_SPACE) || mu_input_key_pressed(inp, MU_KEY_ENTER) ||
             mu_input_mouse_pressed(inp, MU_MOUSE_LEFT))) {
            app->mode = MODE_PLAY;
            app->card_t = 3.0f;
        }
        if (mu_input_key_pressed(inp, MU_KEY_1)) { load_chapter(app, LEVEL_HUSH_HOLLOW, 0.0f); app->mode = MODE_PLAY; }
        if (mu_input_key_pressed(inp, MU_KEY_2)) { load_chapter(app, LEVEL_SLUMBER_REEF, 0.0f); app->mode = MODE_PLAY; }
        if (mu_input_key_pressed(inp, MU_KEY_3)) { load_chapter(app, LEVEL_DROWSY_DRIFTS, 0.0f); app->mode = MODE_PLAY; }
        if (mu_input_key_pressed(inp, MU_KEY_R)) { load_chapter(app, app->level_id, 0.0f); app->mode = MODE_PLAY; }

        float dt = shot_path ? (1.0f / 60.0f) : MU_CLAMP(inp->dt, 0.0f, 0.05f);
        app->time += dt;
        if (app->card_t > 0.0f) app->card_t = fmaxf(0.0f, app->card_t - dt);

        if (app->mode == MODE_PLAY) {
            float tilt_in = (float)mu_input_key_down(inp, MU_KEY_RIGHT) + (float)mu_input_key_down(inp, MU_KEY_D)
                          - (float)mu_input_key_down(inp, MU_KEY_LEFT)  - (float)mu_input_key_down(inp, MU_KEY_A);
            bool jump_down = mu_input_key_down(inp, MU_KEY_SPACE);
            bool split_pr  = mu_input_key_pressed(inp, MU_KEY_DOWN) || mu_input_key_pressed(inp, MU_KEY_S);
            bool gather_dn = mu_input_key_down(inp, MU_KEY_UP) || mu_input_key_down(inp, MU_KEY_W);

            if (app->asleep && (fabsf(tilt_in) > 0.01f || jump_down)) {
                app->asleep = false;
                world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 260.0f, 110.0f);
            }

            if (split_pr) physics_split_all(&app->phys);
            app->phys.gather = gather_dn;

            app->fixed_acc += dt;
            while (app->fixed_acc >= FIXED_DT) {
                float target_tilt = tilt_in * 0.46f;
                float ta = -2.0f * 14.0f * app->phys.tilt_v - 196.0f * (app->phys.tilt - target_tilt);
                app->phys.tilt_v += ta * FIXED_DT;
                app->phys.tilt   += app->phys.tilt_v * FIXED_DT;

                if (jump_down) {
                    app->phys.charging = true;
                    app->phys.charge = fminf(1.0f, app->phys.charge + FIXED_DT * 2.6f);
                } else if (app->phys.charging) {
                    app->phys.charging = false;
                    app->phys.jump_buffer = 0.16f;
                    app->phys.jump_power = MU_CLAMP(app->phys.charge, 0.22f, 1.0f);
                    app->phys.charge = 0.0f;
                }
                for (uint32_t bi = 0; bi < app->phys.body_count; bi++) {
                    Body *b = &app->phys.bodies[bi];
                    float want = app->phys.charging && b->air < 0.1f ? app->phys.charge : 0.0f;
                    b->squash += (want - b->squash) * fminf(1.0f, FIXED_DT * 18.0f);
                }
                if (app->phys.jump_buffer > 0.0f) {
                    app->phys.jump_buffer -= FIXED_DT;
                    if (physics_jump(&app->phys, app->phys.jump_power, 1.0f)) {
                        app->phys.jump_buffer = 0.0f;
                    }
                }
                physics_step(&app->phys, FIXED_DT);
                app->fixed_acc -= FIXED_DT;
            }

            if (app->form != FORM_NONE) {
                app->form_t -= dt;
                if (app->form_t <= 0.0f) { app->form = FORM_NONE; app->form_t = 0.0f; }
            }
            app->phys.form = app->form;
            app->phys.morph = MU_CLAMP(app->phys.morph + dt * (app->form != FORM_NONE ? 7.0f : -5.0f), 0.0f, 1.0f);

            entities_step(&app->ents, &app->world, &app->phys, &app->parts,
                          dt, app->time, &app->form, &app->form_t,
                          &app->finished, &app->cam_shake, &app->dawn_boost);

            if (app->finished) {
                app->finish_t += dt;
                if (app->finish_t > 2.2f) app->mode = MODE_RESULTS;
            } else {
                app->play_time += dt;
            }

            Body *lead = physics_leader(&app->phys);
            if (lead) {
                world_stamp_wake(&app->world, lead->cx, lead->cy, 155.0f + lead->R * 1.4f, 95.0f);
                float tx = lead->cx + MU_CLAMP(lead->vx_avg * 0.24f, -180.0f, 180.0f);
                float ty = lead->cy - 56.0f + MU_CLAMP(lead->vy_avg * 0.07f, -55.0f, 55.0f);
                float k_cx = 1.0f - expf(-6.8f * dt);
                float k_cy = 1.0f - expf(-5.2f * dt);
                app->cam_x += (tx - app->cam_x) * k_cx;
                app->cam_y += (ty - app->cam_y) * k_cy;
                float want_zoom = 1.0f - MU_CLAMP(hypotf(lead->vx_avg, lead->vy_avg) * 0.00014f, 0.0f, 0.08f)
                                       - (lead->wet > 0.2f ? 0.04f : 0.0f);
                app->cam_zoom += (want_zoom - app->cam_zoom) * (1.0f - expf(-3.2f * dt));

                float prog = MU_CLAMP((lead->cx - app->ents.start_x) / fmaxf(app->ents.goal_x - app->ents.start_x, 1.0f), 0.0f, 1.0f);
                float want_dawn = app->finished ? 1.0f : MU_CLAMP(prog * 0.72f + app->dawn_boost, 0.0f, 0.96f);
                if (!app->asleep) app->dawn += (want_dawn - app->dawn) * (1.0f - expf(-1.6f * dt));
            }
            app->cam_tilt += (app->phys.tilt * 0.32f - app->cam_tilt) * (1.0f - expf(-12.0f * dt));
            app->cam_shake = fmaxf(0.0f, app->cam_shake - dt * 2.2f);
        }

        uint32_t ww = 0, wh = 0;
        platform_size(app->plat, &ww, &wh);
        gpu_resize(app->g, ww, wh);
        if (!frame_begin(app->g)) { mu_sleep_ms(16); continue; }

        GpuInfo info = gpu_info(app->g);
        world_upload_wake(app->g, &app->world);

        float base_scale = fminf((float)info.height / DESIGN_H, (float)info.width / MIN_VIEW_W);
        float scale = base_scale * app->cam_zoom;
        float view_w = (float)info.width / scale;
        float view_h = (float)info.height / scale;

        // Transient GPU allocations for FrameData + Sprites + Blobs
        Range fd_rng  = arena_alloc(app->g, ARENA_TRANSIENT, sizeof(FrameData), 16);
        Range sp_rng  = arena_alloc(app->g, ARENA_TRANSIENT, MAX_SPRITES * sizeof(SpriteRec), 16);
        Range bl_rng  = arena_alloc(app->g, ARENA_TRANSIENT, MAX_BLOB_VERTS * sizeof(BlobVert), 16);
        FrameData *fd = (FrameData *)((uint8_t *)buffer_info(app->g, fd_rng.buffer).mapped + fd_rng.offset);
        SpriteRec *sp = (SpriteRec *)((uint8_t *)buffer_info(app->g, sp_rng.buffer).mapped + sp_rng.offset);
        BlobVert  *bv = (BlobVert  *)((uint8_t *)buffer_info(app->g, bl_rng.buffer).mapped + bl_rng.offset);

        memset(fd, 0, sizeof *fd);
        float shake = app->cam_shake * app->cam_shake * 14.0f;
        fd->cam[0] = app->cam_x + sinf(app->time * 51.0f) * shake;
        fd->cam[1] = app->cam_y + cosf(app->time * 43.0f) * shake;
        fd->cam[2] = scale;
        fd->cam[3] = app->cam_tilt;
        fd->view[0] = (float)info.width;
        fd->view[1] = (float)info.height;
        fd->view[2] = base_scale;
        fd->view[3] = app->ents.start_y;
        fd->state[0] = app->time;
        fd->state[1] = app->dawn;
        fd->state[2] = app->world.theme.aurora ? 1.0f : 0.0f;
        fd->state[3] = app->cam_zoom;
        fd->world_dim[0] = app->world.W;
        fd->world_dim[1] = app->world.H;
        fd->world_dim[2] = app->world.cell;
        fd->world_dim[3] = 1.0f;
        fd->grid_dim[0] = (float)app->world.nx;
        fd->grid_dim[1] = (float)app->world.ny;
        fd->grid_dim[2] = 1.0f / scale;
        fd->grid_dim[3] = 1.0f / base_scale;

        float k = MU_CLAMP(app->dawn / 0.7f, 0.0f, 1.0f);
        float kt = k * k * (3.0f - 2.0f * k);
        for (int c = 0; c < 3; c++) fd->tint_night[c] = lerp_f(app->world.theme.night_tint[c], 1.0f, kt);
        fd->tint_night[3] = 0.032f; /* subtle cold-press paper tooth */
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
        for (int c = 0; c < 3; c++) memcpy(fd->water_col[c], app->world.theme.water_col[c], 12);
        fd->water_count = app->phys.water_count;
        for (uint32_t wi = 0; wi < app->phys.water_count && wi < 8; wi++) {
            fd->waters[wi][0] = app->phys.waters[wi].x0;
            fd->waters[wi][1] = app->phys.waters[wi].x1;
            fd->waters[wi][2] = app->phys.waters[wi].y;
            fd->waters[wi][3] = app->phys.waters[wi].y1;
        }
        fd->sdf_id       = image_sampled_id(app->g, app->world.sdf_tex);
        fd->wake_id      = image_sampled_id(app->g, app->world.wake_tex);
        fd->pal_id       = image_sampled_id(app->g, app->world.pal_tex);
        fd->paper_id     = image_sampled_id(app->g, app->as.paper_img);
        fd->marks_id     = image_sampled_id(app->g, app->as.marks_img);
        fd->atlas_id     = image_sampled_id(app->g, app->as.atlas_img);
        fd->linear_samp  = sampler_id(app->g, app->samp_lin);
        fd->nearest_samp = sampler_id(app->g, app->samp_near);
        fd->mirror_samp  = sampler_id(app->g, app->samp_mir);

        uint64_t fd_addr = buffer_info(app->g, fd_rng.buffer).address + fd_rng.offset;
        uint64_t sp_addr = buffer_info(app->g, sp_rng.buffer).address + sp_rng.offset;
        uint64_t bv_addr = buffer_info(app->g, bl_rng.buffer).address + bl_rng.offset;

        // Build blob verts + sprite buckets (backdrop, play, foreground, ui)
        uint32_t bv_cnt = 0, face_cnt = 0;
        uint32_t sp_bg0 = 0, sp_bg1 = 0, sp_play0 = 0, sp_play1 = 0, sp_fg0 = 0, sp_fg1 = 0, sp_ui0 = 0, sp_ui1 = 0;

        sp_bg0 = 0; sp_bg1 = 0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 0, sp, &sp_bg1, MAX_SPRITES);

        sp_play0 = sp_bg1; sp_play1 = sp_play0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 1, sp, &sp_play1, MAX_SPRITES);
        float gx = 1500.0f * sinf(app->phys.tilt), gy = 1500.0f * cosf(app->phys.tilt);
        particles_step_and_draw(&app->parts, &app->as, app->mode == MODE_PLAY ? dt : 0.0f, gx, gy, sp, &sp_play1, MAX_SPRITES);

        float alpha = app->fixed_acc / FIXED_DT;
        blobs_update_and_build(&app->blobs, &app->phys, &app->world, &app->as, alpha,
                               app->mode == MODE_PLAY ? dt : 0.0f, app->time,
                               app->form_t, app->asleep, bv, &bv_cnt, MAX_BLOB_VERTS,
                               sp + sp_play1, &face_cnt, MAX_SPRITES - sp_play1);

        sp_fg0 = sp_play1 + face_cnt; sp_fg1 = sp_fg0;
        entities_draw_world(&app->ents, &app->phys, &app->as, app->time, app->cam_x, app->cam_y, view_w, view_h, 2, sp, &sp_fg1, MAX_SPRITES);

        // UI overlay sprites
        sp_ui0 = sp_fg1; sp_ui1 = sp_ui0;
        float ui_h = (float)info.height, ui_w = (float)info.width;
        float sc_ui = MU_CLAMP(ui_h / 720.0f, 0.65f, 1.8f);
        char hud[64];

        if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_seed"), 42.0f * sc_ui, 38.0f * sc_ui, 26.0f * sc_ui, 1, 1, 1, 0.95f);
            snprintf(hud, sizeof hud, "%d / %d", app->ents.got_seeds, app->ents.total_seeds);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 66.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.98f, 0.95f, 0.86f, 0.95f, true);

            ui_sprite(sp, &sp_ui1, MAX_SPRITES, assets_find(&app->as, "hud_glimmer"), 162.0f * sc_ui, 38.0f * sc_ui, 26.0f * sc_ui, 1, 1, 1, 0.95f);
            snprintf(hud, sizeof hud, "%d / %d", app->ents.got_glims, app->ents.total_glims);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, 186.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.80f, 0.97f, 0.95f, 0.95f, true);

            snprintf(hud, sizeof hud, "Dawn %d%%", (int)(app->dawn * 100.0f + 0.5f));
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, ui_w - 32.0f * sc_ui, 24.0f * sc_ui, 22.0f * sc_ui, 1, 1.0f, 0.92f, 0.72f, 0.92f, true);

            if (app->card_t > 0.0f) {
                float ca = MU_MIN(1.0f, app->card_t * 1.2f) * smooth01(3.2f, 2.5f, app->card_t);
                (void)ca;
                float fade = MU_CLAMP(app->card_t, 0.0f, 1.0f);
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->world.theme.name, ui_w * 0.5f, 88.0f * sc_ui, 42.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, fade, true);
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->world.theme.subtitle, ui_w * 0.5f, 134.0f * sc_ui, 20.0f * sc_ui, 0, 0.88f, 0.84f, 0.96f, fade * 0.85f, true);
            }
            if (app->asleep) {
                ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "A/D Tilt   |   Hold Space Hop   |   S Split   |   W Gather",
                           ui_w * 0.5f, ui_h - 48.0f * sc_ui, 20.0f * sc_ui, 0, 0.95f, 0.92f, 0.88f, 0.85f, true);
            }
        } else if (app->mode == MODE_TITLE) {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "DAWNLINGS", ui_w * 0.5f, ui_h * 0.28f, 78.0f * sc_ui, 0, 1.0f, 0.95f, 0.84f, 0.98f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, app->world.theme.name, ui_w * 0.5f, ui_h * 0.42f, 30.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.92f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Press SPACE or Click to Awaken", ui_w * 0.5f, ui_h * 0.54f, 24.0f * sc_ui, 0, 1.0f, 0.86f, 0.58f, 0.80f + 0.2f * sinf(app->time * 3.5f), true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Chapters: [1] Lantern Glade   [2] Pearl Tides   [3] Starlight Spire",
                       ui_w * 0.5f, ui_h - 56.0f * sc_ui, 18.0f * sc_ui, 0, 0.85f, 0.84f, 0.92f, 0.78f, true);
        } else if (app->mode == MODE_PAUSED) {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "PAUSED", ui_w * 0.5f, ui_h * 0.40f, 54.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, 0.98f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "ESC Resume   |   R Restart   |   1 / 2 / 3 Chapter",
                       ui_w * 0.5f, ui_h * 0.52f, 22.0f * sc_ui, 0, 0.88f, 0.90f, 0.98f, 0.90f, true);
        } else {
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "VALLEY AWAKENED", ui_w * 0.5f, ui_h * 0.34f, 58.0f * sc_ui, 0, 1.0f, 0.94f, 0.72f, 0.98f, true);
            snprintf(hud, sizeof hud, "Sunseeds %d/%d   |   Glimmers %d/%d   |   Secrets %d/%d",
                     app->ents.got_seeds, app->ents.total_seeds, app->ents.got_glims, app->ents.total_glims,
                     app->ents.got_secrets, app->ents.total_secrets);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.48f, 24.0f * sc_ui, 0, 0.98f, 0.96f, 0.92f, 0.95f, true);
            ui_text_id(app->g, &app->as, sp, &sp_ui1, MAX_SPRITES, "Press R to Replay   |   1 / 2 / 3 Next Chapter",
                       ui_w * 0.5f, ui_h * 0.60f, 22.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.90f, true);
        }

        // ---- PASS 1: SCENE -> color_rt ----
        DrawPush dp = { .fd_addr = fd_addr, .sprites_addr = sp_addr, .blobs_addr = bv_addr };
        Pass *p = begin_pass(app->g, &(PassDesc){
            .name = "scene",
            .pipe = app->pipe_sky,
            .state = app->st_opaque,
            .colors = { attach_write(app->color_rt) },
            .color_count = 1,
            .images = {
                use_sampled(app->world.sdf_tex),
                use_sampled(app->world.pal_tex),
                use_sampled(app->world.wake_tex),
                use_sampled(app->as.paper_img),
                use_sampled(app->as.marks_img),
                use_sampled(app->as.atlas_img),
            },
            .image_count = 6,
        });
        draw(p, BYTE_SPAN(dp), 3, 1);

        // Cavern backdrop
        bind_pipe(p, app->pipe_back);
        set_state(p, app->st_premul);
        draw(p, BYTE_SPAN(dp), 3, 1);

        // Backdrop parallax silhouettes
        if (sp_bg1 > sp_bg0) {
            DrawPush dp_bg = dp;
            dp_bg.sprites_addr = sp_addr + (uint64_t)sp_bg0 * sizeof(SpriteRec);
            dp_bg.extra[0] = 0.55f;
            bind_pipe(p, app->pipe_sprite);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp_bg), 6, sp_bg1 - sp_bg0);
        }

        // Play-layer flora, props, collectibles & particles
        if (sp_play1 > sp_play0) {
            DrawPush dp_pl = dp;
            dp_pl.sprites_addr = sp_addr + (uint64_t)sp_play0 * sizeof(SpriteRec);
            dp_pl.extra[0] = 1.0f;
            bind_pipe(p, app->pipe_sprite);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp_pl), 6, sp_play1 - sp_play0);
        }

        // Soft-body Dawnlings + faces/lanterns
        if (bv_cnt > 0) {
            bind_pipe(p, app->pipe_blob);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp), bv_cnt, 1);
        }
        if (face_cnt > 0) {
            DrawPush dp_fc = dp;
            dp_fc.sprites_addr = sp_addr + (uint64_t)sp_play1 * sizeof(SpriteRec);
            dp_fc.extra[0] = 1.0f;
            bind_pipe(p, app->pipe_sprite);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp_fc), 6, face_cnt);
        }

        // Translucent water pools
        if (app->phys.water_count > 0) {
            bind_pipe(p, app->pipe_water);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp), 3, 1);
        }

        // Inked terrain strata
        bind_pipe(p, app->pipe_terrain);
        set_state(p, app->st_premul);
        draw(p, BYTE_SPAN(dp), 3, 1);

        // Hollow Knight-style dark foreground framing silhouettes
        if (sp_fg1 > sp_fg0) {
            DrawPush dp_fg = dp;
            dp_fg.sprites_addr = sp_addr + (uint64_t)sp_fg0 * sizeof(SpriteRec);
            dp_fg.extra[0] = 1.28f;
            bind_pipe(p, app->pipe_sprite);
            set_state(p, app->st_premul);
            draw(p, BYTE_SPAN(dp_fg), 6, sp_fg1 - sp_fg0);
        }
        end_pass(p);

        // ---- PASS 2: RESTRAINED BLOOM PYRAMID ----
        uint32_t bloom_levels = MU_MIN((uint32_t)BLOOM_LEVELS, 32u - mu_leading_zeroes_u32(MU_MAX(MU_MAX(info.width, info.height) >> 1, 1u)));
        for (uint32_t i = 0; i < bloom_levels; i++) {
            ImageSub src = i ? SUB_MIP(app->bloom_rt, (uint16_t)(i - 1u), 1) : SUB(app->color_rt);
            uint32_t sw = MU_MAX(info.width >> i, 1u), sh = MU_MAX(info.height >> i, 1u);
            DrawPush bp = dp;
            bp.u0 = image_sub_sampled_id(app->g, src);
            bp.u1 = fd->linear_samp;
            bp.extra[0] = 1.0f / (float)sw;
            bp.extra[1] = 1.0f / (float)sh;
            bp.extra[2] = 1.05f; /* high threshold: only luminous lanterns/seeds glow */
            bp.extra[3] = 0.45f;
            p = begin_pass(app->g, &(PassDesc){
                .name = i ? "bloom_down" : "bloom_pre",
                .pipe = i ? app->pipe_down : app->pipe_prefilter,
                .state = app->st_opaque,
                .colors = { attach_sub(SUB_MIP(app->bloom_rt, (uint16_t)i, 1), DONT_CARE, STORE) },
                .color_count = 1,
                .images = { use_image(src, ACC_READ, IMAGE_SAMPLED) },
                .image_count = 1,
            });
            draw(p, BYTE_SPAN(bp), 3, 1);
            end_pass(p);
        }
        for (int i = (int)bloom_levels - 1; i > 0; i--) {
            ImageSub src = SUB_MIP(app->bloom_rt, (uint16_t)i, 1);
            DrawPush bp = dp;
            bp.u0 = image_sub_sampled_id(app->g, src);
            bp.u1 = fd->linear_samp;
            bp.extra[0] = 1.0f / (float)MU_MAX(info.width >> (i + 1), 1u);
            bp.extra[1] = 1.0f / (float)MU_MAX(info.height >> (i + 1), 1u);
            p = begin_pass(app->g, &(PassDesc){
                .name = "bloom_up",
                .pipe = app->pipe_up,
                .state = app->st_add,
                .colors = { attach_sub(SUB_MIP(app->bloom_rt, (uint16_t)(i - 1), 1), LOAD, STORE) },
                .color_count = 1,
                .images = { use_image(src, ACC_READ, IMAGE_SAMPLED) },
                .image_count = 1,
            });
            draw(p, BYTE_SPAN(bp), 3, 1);
            end_pass(p);
        }

        // ---- PASS 3: COMPOSITE + CRISP UI OVERLAY ----
        bool capture = mu_input_key_pressed(inp, MU_KEY_F2) || (shot_path && frame + 1 == frame_limit);
        Image outputs[2] = { frame_image(app->g), app->shot_rt };
        uint32_t out_n = 1u + (uint32_t)capture;
        for (uint32_t oi = 0; oi < out_n; oi++) {
            DrawPush cp = dp;
            cp.u0 = image_sampled_id(app->g, app->color_rt);
            cp.u1 = image_sub_sampled_id(app->g, SUB(app->bloom_rt));
            cp.extra[0] = 0.28f; /* restrained painterly bloom strength */
            p = begin_pass(app->g, &(PassDesc){
                .name = "composite",
                .pipe = app->pipe_comp,
                .state = app->st_opaque,
                .colors = { attach_write(outputs[oi]) },
                .color_count = 1,
                .images = { use_sampled(app->color_rt), use_sampled(app->bloom_rt), use_sampled(app->as.paper_img),
                            use_sampled(app->as.atlas_img), use_sampled(app->as.font_img) },
                .image_count = 5,
            });
            draw(p, BYTE_SPAN(cp), 3, 1);
            if (sp_ui1 > sp_ui0) {
                DrawPush up = dp;
                up.sprites_addr = sp_addr + (uint64_t)sp_ui0 * sizeof(SpriteRec);
                up.u0 = 1u;
                bind_pipe(p, app->pipe_sprite);
                set_state(p, app->st_premul);
                draw(p, BYTE_SPAN(up), 6, sp_ui1 - sp_ui0);
            }
            end_pass(p);
        }

        frame_end(app->g);

        if (capture) {
            shot_pixels = realloc(shot_pixels, (size_t)info.width * info.height * 4);
            Readback *rb = readback_image(app->g, SUB(app->shot_rt), (DataSpan){ shot_pixels, info.width * info.height * 4 });
            readback_ready(app->g, rb, true);
            readback_release(app->g, rb);
            const char *out_file = shot_path ? shot_path : "dawnlings_shot.png";
            stbi_write_png(out_file, (int)info.width, (int)info.height, 4, shot_pixels, (int)info.width * 4);
            printf("Wrote %s (%ux%u)\n", out_file, info.width, info.height);
        }
        frame++;
    }

    gpu_wait_idle(app->g);
    int failed = gpu_error(app->g)[0] != 0;
    if (failed) fprintf(stderr, "dawnlings gpu error: %s\n", gpu_error(app->g));
    free(shot_pixels);
    world_free(app->g, &app->world);
    gpu_destroy(app->g);
    platform_destroy(app->plat);
    free(app);
    return failed;
}
