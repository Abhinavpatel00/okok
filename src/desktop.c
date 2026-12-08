/*
 * desktop.c — Dawnlings desktop entry point & Vulkan renderer
 */

#include "dawnlings.h"

#include <limits.h>

#include "mu/mu_easing.h"
#include "mu/mu_input.h"
#include "mu/mu_time.h"
#include "platform.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

PUSH(DrawPush, uint64_t fd_addr; uint64_t sprites_addr; uint64_t blobs_addr; uint32_t u0; uint32_t u1; float extra[4];
     uint32_t u2; uint32_t u3;);
_Static_assert(offsetof(DrawPush, extra) == 32, "DrawPush ABI");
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
