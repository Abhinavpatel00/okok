#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif

#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "dawn.h"
#include "mu/mu_macros.h"
#include "spirv.h"

#define TAG "dawnlings"
#define LOGI(...) ((void)__android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__))
#define LOGE(...) ((void)__android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__))

#ifdef DAWN_PROFILE
#define PROFILE_BEGIN(g, name) profile_begin((g), (name))
#define PROFILE_END(g) profile_end((g))
#else
#define PROFILE_BEGIN(g, name) ((void)0)
#define PROFILE_END(g) ((void)0)
#endif

#ifdef DAWN_VK_VALIDATION
#define ENABLE_VK_VALIDATION true
#else
#define ENABLE_VK_VALIDATION false
#endif

#define DESIGN_H       820.0f
#define MIN_VIEW_W     1200.0f
#define FIXED_DT       (1.0f / 240.0f)
#define BLOOM_LEVELS   4u

#define FD_SIZE_ALN    1024u
#define SP_SIZE_ALN    (((uint32_t)(MAX_SPRITES * sizeof(SpriteRec)) + 255u) & ~255u)
#define BL_SIZE_ALN    (((uint32_t)(MAX_BLOB_VERTS * sizeof(BlobVert)) + 255u) & ~255u)
#define FD_OFF         0u
#define SP_OFF         FD_SIZE_ALN
#define BL_OFF         (SP_OFF + SP_SIZE_ALN)
#define FRAME_SLOT_SZ  (BL_OFF + BL_SIZE_ALN)

typedef enum GameMode {
    MODE_TITLE = 0,
    MODE_PLAY,
    MODE_PAUSED,
    MODE_RESULTS
} GameMode;

typedef struct TouchPtr {
    int32_t id;
    float   x, y;
    float   start_x, start_y;
    bool    active;
    uint8_t role; /* 0=none/title, 1=tilt, 2=hop, 3=split, 4=gather */
} TouchPtr;

typedef struct App {
    struct android_app *android;
    Gpu         *g;
    VkSurfaceKHR surface;
    bool         built, have_surface, pipe_saved;

    Sampler      samp_lin, samp_near, samp_rep;
    Image        color_rt, bloom_rt;
    Buffer       frame_bufs[FRAMES_IN_FLIGHT];
    uint8_t     *frame_ptrs[FRAMES_IN_FLIGHT];
    uint32_t     frame_idx;

    Pipe         pipe_sky, pipe_back, pipe_terrain, pipe_water, pipe_sprite, pipe_blob;
    Pipe         pipe_prefilter, pipe_down, pipe_up, pipe_comp;
    DrawState    st_opaque, st_premul, st_add;

    Assets       as;
    World        world;
    Physics      phys;
    Blobs        blobs;
    Entities     ents;
    ParticlePool parts;

    LevelId      level_id, start_biome;
    GameMode     mode;
    bool         asleep, finished;
    float        time, play_time, finish_t, card_t;
    float        dawn, dawn_boost, fixed_acc;
    FormKind     form;
    float        form_t;
    float        cam_x, cam_y, cam_zoom, cam_tilt, cam_shake;

    uint32_t     stage, best_stage;
    uint64_t     run_seed;
    int32_t      run_score, best_score;

    TouchPtr     touches[8];
    float        touch_tilt;
    bool         touch_hop, touch_split_req, touch_gather;
    double       last_t;
} App;

static double now_s(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static float lerp_f(float a, float b, float t) { return a + (b - a) * t; }
static float smooth01(float e0, float e1, float x) {
    float t = MU_CLAMP((x - e0) / (e1 - e0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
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
    if (!p[0] || !a->g) return;
    size_t sz = gpu_save_pipeline_cache(a->g, NULL, 0);
    if (!sz || sz > (4u << 20)) return;
    void *buf = malloc(sz);
    if (!buf) return;
    size_t n = gpu_save_pipeline_cache(a->g, buf, sz);
    if (n > 0) {
        FILE *f = fopen(p, "wb");
        if (f) { fwrite(buf, 1, n, f); fclose(f); }
    }
    free(buf);
    a->pipe_saved = true;
}

static void trigger_haptic(App *a, int kind) {
    if (!a->android || !a->android->activity || !a->android->activity->clazz) return;
    JavaVM *vm = a->android->activity->vm;
    JNIEnv *env = NULL;
    bool attached = false;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) return;
        attached = true;
    }
    if ((*env)->PushLocalFrame(env, 8) == JNI_OK) {
        jobject act = a->android->activity->clazz;
        jclass act_cls = (*env)->GetObjectClass(env, act);
        jmethodID get_win = act_cls ? (*env)->GetMethodID(env, act_cls, "getWindow", "()Landroid/view/Window;") : NULL;
        jobject win = get_win ? (*env)->CallObjectMethod(env, act, get_win) : NULL;
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); win = NULL; }
        jclass win_cls = win ? (*env)->GetObjectClass(env, win) : NULL;
        jmethodID get_dec = win_cls ? (*env)->GetMethodID(env, win_cls, "getDecorView", "()Landroid/view/View;") : NULL;
        jobject dec = get_dec ? (*env)->CallObjectMethod(env, win, get_dec) : NULL;
        if ((*env)->ExceptionCheck(env)) { (*env)->ExceptionClear(env); dec = NULL; }
        if (dec) {
            jclass vcls = (*env)->GetObjectClass(env, dec);
            jmethodID perf = vcls ? (*env)->GetMethodID(env, vcls, "performHapticFeedback", "(I)Z") : NULL;
            if (perf) (void)(*env)->CallBooleanMethod(env, dec, perf, kind ? 1 : 4);
            if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        }
        (*env)->PopLocalFrame(env, NULL);
    }
    if (attached) (*vm)->DetachCurrentThread(vm);
}

static void eval_sky(const LevelTheme *th, float dawn,
                     float out_top[4], float out_mid[4], float out_hor[4], float out_sun[4],
                     float out_hills[4][3]) {
    float t1 = smooth01(0.0f, 0.45f, dawn);
    float t2 = smooth01(0.35f, 1.0f, dawn);
    const SkyStop *n = &th->sky_night, *r = &th->sky_rise, *d = &th->sky_day;
    for (int c = 0; c < 3; c++) {
        out_top[c] = lerp_f(lerp_f(n->top[c], r->top[c], t1), d->top[c], t2);
        out_mid[c] = lerp_f(lerp_f(n->mid[c], r->mid[c], t1), d->mid[c], t2);
        out_hor[c] = lerp_f(lerp_f(n->hor[c], r->hor[c], t1), d->hor[c], t2);
        out_sun[c] = lerp_f(lerp_f(n->sun[c], r->sun[c], t1), d->sun[c], t2);
        for (int h = 0; h < 4; h++) {
            out_hills[h][c] = lerp_f(lerp_f(n->hills[h][c], r->hills[h][c], t1), d->hills[h][c], t2);
        }
    }
    out_top[3] = out_mid[3] = out_hor[3] = out_sun[3] = 1.0f;
}

static void ui_sprite(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp,
                      float x, float y, float h_px, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp) return;
    float w_px = h_px * (sp->w / fmaxf(sp->h, 1.0f));
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = { x, y, w_px, h_px },
        .anchor_rot = { 0.5f, 0.5f, 0.0f, 0.0f },
        .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
        .color      = { r, g, b, a },
        .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
    };
}

static void ui_sprite_rot(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp,
                          float x, float y, float h_px, float rot, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp) return;
    float w_px = h_px * (sp->w / fmaxf(sp->h, 1.0f));
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = { x, y, w_px, h_px },
        .anchor_rot = { 0.5f, 0.5f, rot, 0.0f },
        .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
        .color      = { r, g, b, a },
        .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
    };
}

static void ui_text(const Assets *as, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt,
                    const char *txt, float x, float y, float px_h, int align,
                    float r, float g, float b, float a, bool shadow) {
    float scale = px_h / fmaxf(as->font_size, 1.0f);
    float total_w = 0.0f;
    for (const char *p = txt; *p; p++) {
        uint8_t c = (uint8_t)*p;
        if (c < MAX_GLYPHS && as->glyphs[c].valid) total_w += as->glyphs[c].adv * scale;
    }
    int passes = shadow ? 2 : 1;
    for (int pass = 0; pass < passes; pass++) {
        float off = (shadow && pass == 0) ? 2.0f : 0.0f;
        float cr = (shadow && pass == 0) ? 0.05f : r;
        float cg = (shadow && pass == 0) ? 0.03f : g;
        float cb = (shadow && pass == 0) ? 0.12f : b;
        float ca = (shadow && pass == 0) ? a * 0.72f : a;
        float cx = x + off;
        if (align == 0) cx -= total_w * 0.5f;
        else if (align > 0) cx -= total_w;
        for (const char *p = txt; *p; p++) {
            uint8_t c = (uint8_t)*p;
            if (c >= MAX_GLYPHS || !as->glyphs[c].valid) continue;
            const GlyphInfo *gi = &as->glyphs[c];
            if (*cnt < max_cnt && c != ' ') {
                out[(*cnt)++] = (SpriteRec){
                    .pos_size   = { cx + gi->bx * scale, y + off + gi->by * scale, gi->w * scale, gi->h * scale },
                    .anchor_rot = { 0.0f, 0.0f, 0.0f, 0.0f },
                    .uv         = { gi->u0, gi->v0, gi->u1, gi->v1 },
                    .color      = { cr, cg, cb, ca },
                    .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
                };
            }
            cx += gi->adv * scale;
        }
    }
}

typedef struct DawnSave {
    uint32_t magic;
    uint32_t best_stage;
    int32_t  best_score;
} DawnSave;

static void load_save(App *a) {
    char p[512];
    data_file_path(a, "dawn_save.bin", p, sizeof p);
    if (!p[0]) return;
    FILE *f = fopen(p, "rb");
    if (!f) return;
    DawnSave s = {0};
    if (fread(&s, sizeof s, 1, f) == 1 && s.magic == 0x4441574Eu) {
        a->best_stage = s.best_stage;
        a->best_score = s.best_score;
    }
    fclose(f);
}

static void write_save(App *a) {
    int32_t total = a->run_score + a->ents.score;
    if (a->stage > a->best_stage) a->best_stage = a->stage;
    if (total > a->best_score) a->best_score = total;
    char p[512];
    data_file_path(a, "dawn_save.bin", p, sizeof p);
    if (!p[0]) return;
    FILE *f = fopen(p, "wb");
    if (!f) return;
    DawnSave s = { 0x4441574Eu, a->best_stage, a->best_score };
    fwrite(&s, sizeof s, 1, f);
    fclose(f);
}

static void load_stage(App *app, uint32_t stage, uint64_t seed, LevelId start_biome, float dawn_val, int carry_swarm) {
    gpu_wait_idle(app->g);
    world_free(app->g, &app->world);
    app->stage = stage;
    app->run_seed = seed;
    app->start_biome = start_biome;
    app->level_id = (LevelId)(((uint32_t)start_biome + (stage - 1u)) % LEVEL_COUNT);
    level_build_stage(stage, seed, start_biome, &app->world, &app->phys, &app->ents, carry_swarm);
    world_finalize(app->g, &app->world);
    if (gpu_error(app->g)[0]) LOGE("world upload failed: %s", gpu_error(app->g));
    blobs_init(&app->blobs);
    memset(&app->parts, 0, sizeof app->parts);
    mu_pcg32_init(&app->parts.rng, seed ^ ((uint64_t)stage * 131u), 3u);

    app->asleep = dawn_val <= 0.01f && stage == 1u;
    app->finished = false;
    app->play_time = 0.0f;
    app->finish_t = 0.0f;
    app->card_t = 3.2f;
    app->dawn = dawn_val;
    app->dawn_boost = dawn_val;
    app->form = FORM_NONE;
    app->form_t = 0.0f;
    app->fixed_acc = 0.0f;
    app->cam_x = app->ents.start_x;
    app->cam_y = app->ents.start_y - 60.0f;
    app->cam_zoom = 1.0f;
    app->cam_tilt = 0.0f;
    app->cam_shake = 0.0f;
}

static void load_chapter(App *app, LevelId id, float dawn_val) {
    app->run_score = 0;
    uint64_t seed = 0xDA001000ULL ^ (uint64_t)(now_s() * 1000.0) ^ ((uint64_t)id * 7919u);
    load_stage(app, 1u, seed, id, dawn_val, 1);
}

static bool create_vk_surface(App *a) {
    VkAndroidSurfaceCreateInfoKHR ci = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
        .window = a->android->window,
    };
    PFN_vkCreateAndroidSurfaceKHR make = (PFN_vkCreateAndroidSurfaceKHR)
        vkGetInstanceProcAddr(gpu_raw_instance(a->g), "vkCreateAndroidSurfaceKHR");
    if (!make || make(gpu_raw_instance(a->g), &ci, NULL, &a->surface) != VK_SUCCESS) {
        LOGE("vkCreateAndroidSurfaceKHR failed");
        return false;
    }
    return true;
}

static bool build_app(App *app) {
    uint32_t w = (uint32_t)ANativeWindow_getWidth(app->android->window);
    uint32_t h = (uint32_t)ANativeWindow_getHeight(app->android->window);
    if (!w || !h) { w = 1340; h = 800; }

    void *pc_buf = NULL;
    size_t pc_sz = 0;
    char p[512];
    data_file_path(app, "vk_pipe.bin", p, sizeof p);
    if (p[0]) {
        FILE *f = fopen(p, "rb");
        if (f) {
            if (fseek(f, 0, SEEK_END) == 0) {
                long sz = ftell(f);
                if (sz > 0 && sz <= (4L << 20) && fseek(f, 0, SEEK_SET) == 0) {
                    pc_buf = malloc((size_t)sz);
                    if (pc_buf && fread(pc_buf, 1, (size_t)sz, f) == (size_t)sz) pc_sz = (size_t)sz;
                    else { free(pc_buf); pc_buf = NULL; }
                }
            }
            fclose(f);
        }
    }

    app->g = gpu_create(&(GpuDesc){
        .name = TAG,
        .width = w,
        .height = h,
        .enable_validation = ENABLE_VK_VALIDATION,
        .vsync = true,
        .enable_async_frames = true,
    #ifdef DAWN_PROFILE
        .enable_graphics_profiler = true,
    #endif
        .size_of_staging_pool = 16u << 20, // level SDF uploads (~11 MB) exceed the 8 MiB default
        .initial_pipeline_cache = { pc_buf, (uint32_t)pc_sz },
    });
    free(pc_buf);
    if (!app->g || !create_vk_surface(app) || !gpu_set_surface(app->g, app->surface)) {
        LOGE("gpu init failed: %s", app->g ? gpu_error(app->g) : "oom");
        return false;
    }

    GpuInfo gi = gpu_info(app->g);
    LOGI("GPU=%s %ux%u vk=%u.%u bindless=%d", gi.name, gi.width, gi.height,
         VK_API_VERSION_MAJOR(gi.vulkan_api_version), VK_API_VERSION_MINOR(gi.vulkan_api_version),
         gi.descriptor_indexing ? 1 : 0);

    assets_set_android_manager(app->android->activity->assetManager);
    assets_load(app->g, &app->as);
    if (gpu_error(app->g)[0]) LOGE("asset upload failed: %s", gpu_error(app->g));

    app->samp_lin  = sampler_linear_clamp(app->g);
    app->samp_near = sampler_nearest_clamp(app->g);
    app->samp_rep  = sampler_linear_repeat(app->g);

    app->color_rt = image_create(app->g, &(ImageDesc){
        .name = "color", .frame_shift = 1, .format = FMT_RGBA16F,
        .usage = IMG_ATTACH | IMG_SAMPLED,
    });
    app->bloom_rt = image_create(app->g, &(ImageDesc){
        .name = "bloom", .frame_shift = 1, .mips = BLOOM_LEVELS,
        .format = FMT_RGBA16F, .usage = IMG_ATTACH | IMG_SAMPLED,
    });

    for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) {
        app->frame_bufs[i] = buffer_create(app->g, &(BufferDesc){
            .name = "frame", .size = FRAME_SLOT_SZ,
            .usage = BUF_DEVICE | BUF_UNIFORM, .host_visible = true,
        });
        app->frame_ptrs[i] = (uint8_t *)buffer_info(app->g, app->frame_bufs[i]).mapped;
        if (!app->frame_ptrs[i]) { LOGE("buffer map failed"); return false; }
    }

    ShaderId vs_scr   = shader_load(app->g, &(ShaderDesc){ .code = { vs_screen_spv, sizeof vs_screen_spv }, .entry = "vs_screen", .stage = STAGE_VERTEX });
    ShaderId fs_sky   = shader_load(app->g, &(ShaderDesc){ .code = { fs_sky_spv, sizeof fs_sky_spv }, .entry = "fs_sky", .stage = STAGE_FRAGMENT });
    ShaderId fs_back  = shader_load(app->g, &(ShaderDesc){ .code = { fs_back_spv, sizeof fs_back_spv }, .entry = "fs_back", .stage = STAGE_FRAGMENT });
    ShaderId fs_terr  = shader_load(app->g, &(ShaderDesc){ .code = { fs_terrain_spv, sizeof fs_terrain_spv }, .entry = "fs_terrain", .stage = STAGE_FRAGMENT });
    ShaderId fs_wat   = shader_load(app->g, &(ShaderDesc){ .code = { fs_water_spv, sizeof fs_water_spv }, .entry = "fs_water", .stage = STAGE_FRAGMENT });
    ShaderId vs_spr   = shader_load(app->g, &(ShaderDesc){ .code = { vs_sprite_spv, sizeof vs_sprite_spv }, .entry = "vs_sprite", .stage = STAGE_VERTEX });
    ShaderId fs_spr   = shader_load(app->g, &(ShaderDesc){ .code = { fs_sprite_spv, sizeof fs_sprite_spv }, .entry = "fs_sprite", .stage = STAGE_FRAGMENT });
    ShaderId vs_blb   = shader_load(app->g, &(ShaderDesc){ .code = { vs_blob_spv, sizeof vs_blob_spv }, .entry = "vs_blob", .stage = STAGE_VERTEX });
    ShaderId fs_blb   = shader_load(app->g, &(ShaderDesc){ .code = { fs_blob_spv, sizeof fs_blob_spv }, .entry = "fs_blob", .stage = STAGE_FRAGMENT });
    ShaderId fs_pre   = shader_load(app->g, &(ShaderDesc){ .code = { fs_bloom_prefilter_spv, sizeof fs_bloom_prefilter_spv }, .entry = "fs_bloom_prefilter", .stage = STAGE_FRAGMENT });
    ShaderId fs_down  = shader_load(app->g, &(ShaderDesc){ .code = { fs_bloom_down_spv, sizeof fs_bloom_down_spv }, .entry = "fs_bloom_down", .stage = STAGE_FRAGMENT });
    ShaderId fs_up    = shader_load(app->g, &(ShaderDesc){ .code = { fs_bloom_up_spv, sizeof fs_bloom_up_spv }, .entry = "fs_bloom_up", .stage = STAGE_FRAGMENT });
    ShaderId fs_comp  = shader_load(app->g, &(ShaderDesc){ .code = { fs_composite_spv, sizeof fs_composite_spv }, .entry = "fs_composite", .stage = STAGE_FRAGMENT });

    app->st_opaque = draw_state_opaque(SC_1, CULL_NONE);
    app->st_opaque.depth_compare = CMP_NONE; app->st_opaque.depth_write = 0;
    app->st_premul = app->st_opaque; app->st_premul.blend = BLEND_PREMUL;
    app->st_add    = app->st_opaque; app->st_add.blend = BLEND_ADD;

    PassFormat fmt_scene = { .colors = { FMT_RGBA16F }, .color_count = 1 };
    PassFormat fmt_bloom = { .colors = { FMT_RGBA16F }, .color_count = 1 };
    PassFormat fmt_comp  = { .colors = { frame_format(app->g) }, .color_count = 1 };

    app->pipe_sky       = pipe_create(app->g, &(PipeDesc){ .name = "sky",     .vertex = vs_scr, .fragment = fs_sky,  .state = app->st_opaque, .format = fmt_scene });
    app->pipe_back      = pipe_create(app->g, &(PipeDesc){ .name = "back",    .vertex = vs_scr, .fragment = fs_back, .state = app->st_premul, .format = fmt_scene });
    app->pipe_terrain   = pipe_create(app->g, &(PipeDesc){ .name = "terrain", .vertex = vs_scr, .fragment = fs_terr, .state = app->st_premul, .format = fmt_scene });
    app->pipe_water     = pipe_create(app->g, &(PipeDesc){ .name = "water",   .vertex = vs_scr, .fragment = fs_wat,  .state = app->st_premul, .format = fmt_scene });
    app->pipe_sprite    = pipe_create(app->g, &(PipeDesc){ .name = "sprite",  .vertex = vs_spr, .fragment = fs_spr,  .state = app->st_premul, .format = fmt_scene });
    pipe_warm(app->g, app->pipe_sprite, app->st_premul, fmt_comp);
    app->pipe_blob      = pipe_create(app->g, &(PipeDesc){ .name = "blob",    .vertex = vs_blb, .fragment = fs_blb,  .state = app->st_opaque, .format = fmt_scene });
    pipe_warm(app->g, app->pipe_blob, app->st_premul, fmt_scene);
    app->pipe_prefilter = pipe_create(app->g, &(PipeDesc){ .name = "b_pre",   .vertex = vs_scr, .fragment = fs_pre,  .state = app->st_opaque, .format = fmt_bloom });
    app->pipe_down      = pipe_create(app->g, &(PipeDesc){ .name = "b_down",  .vertex = vs_scr, .fragment = fs_down, .state = app->st_opaque, .format = fmt_bloom });
    app->pipe_up        = pipe_create(app->g, &(PipeDesc){ .name = "b_up",    .vertex = vs_scr, .fragment = fs_up,   .state = app->st_add,    .format = fmt_bloom });
    app->pipe_comp      = pipe_create(app->g, &(PipeDesc){ .name = "comp",    .vertex = vs_scr, .fragment = fs_comp, .state = app->st_opaque, .format = fmt_comp });
    /* vk_mobile resolves (pipe, state, format) at bind time and never compiles
     * on its own, so the variants used when a pass switches state mid-flight
     * have to be warmed here. */
    pipe_warm(app->g, app->pipe_sky, app->st_premul, fmt_scene);
    pipe_warm(app->g, app->pipe_comp, app->st_premul, fmt_comp);

    load_save(app);
    load_chapter(app, LEVEL_HUSH_HOLLOW, 0.0f);
    app->mode = MODE_TITLE;
    app->last_t = now_s();
    app->built = true;
    app->have_surface = true;
    LOGI("Dawnlings mobile initialized cleanly");
    return true;
}

static void update_touch_actions(App *app) {
    GpuInfo info = gpu_info(app->g);
    float w = (float)info.width, h = (float)info.height;
    float sc = MU_CLAMP(h / 720.0f, 0.7f, 1.8f);

    float hop_x = w - 96.0f * sc, hop_y = h - 98.0f * sc, hop_r = 76.0f * sc;
    float gath_x = w - 210.0f * sc, gath_y = h - 84.0f * sc, gath_r = 56.0f * sc;
    float spl_x = w - 182.0f * sc, spl_y = h - 190.0f * sc, spl_r = 56.0f * sc;

    app->touch_tilt = 0.0f;
    app->touch_hop = false;
    app->touch_gather = false;

    for (int i = 0; i < 8; i++) {
        TouchPtr *t = &app->touches[i];
        if (!t->active) continue;
        if (t->role == 1) {
            float pad_cx = 165.0f * sc;
            float span = 96.0f * sc;
            float dx = t->x - pad_cx;
            app->touch_tilt = MU_CLAMP(dx / span, -1.0f, 1.0f);
        } else if (t->role == 2) {
            app->touch_hop = true;
        } else if (t->role == 4) {
            app->touch_gather = true;
        } else if (t->role == 0) {
            if (hypotf(t->x - hop_x, t->y - hop_y) <= hop_r) t->role = 2, app->touch_hop = true;
            else if (hypotf(t->x - gath_x, t->y - gath_y) <= gath_r) t->role = 4, app->touch_gather = true;
            else if (hypotf(t->x - spl_x, t->y - spl_y) <= spl_r) { t->role = 3; app->touch_split_req = true; }
            else if (t->x < w * 0.45f) {
                t->role = 1;
                float pad_cx = 165.0f * sc;
                app->touch_tilt = MU_CLAMP((t->x - pad_cx) / (96.0f * sc), -1.0f, 1.0f);
            }
        }
    }
}

static void handle_touch_down(App *app, int32_t id, float x, float y) {
    GpuInfo info = gpu_info(app->g);
    float w = (float)info.width, h = (float)info.height;
    float sc = MU_CLAMP(h / 720.0f, 0.7f, 1.8f);

    if (app->mode == MODE_TITLE) {
        if (y > h - 105.0f * sc) {
            if (x < w * 0.36f) load_chapter(app, LEVEL_HUSH_HOLLOW, 0.0f);
            else if (x < w * 0.66f) load_chapter(app, LEVEL_SLUMBER_REEF, 0.0f);
            else load_chapter(app, LEVEL_DROWSY_DRIFTS, 0.0f);
        } else {
            app->mode = MODE_PLAY;
            app->card_t = 3.0f;
            trigger_haptic(app, 0);
        }
        return;
    }
    if (app->mode == MODE_PAUSED) {
        if (y < h * 0.46f) app->mode = MODE_PLAY;
        else if (y < h * 0.62f) { load_chapter(app, app->level_id, 0.0f); app->mode = MODE_PLAY; }
        else {
            if (x < w * 0.36f) load_chapter(app, LEVEL_HUSH_HOLLOW, 0.0f);
            else if (x < w * 0.66f) load_chapter(app, LEVEL_SLUMBER_REEF, 0.0f);
            else load_chapter(app, LEVEL_DROWSY_DRIFTS, 0.0f);
            app->mode = MODE_PLAY;
        }
        trigger_haptic(app, 0);
        return;
    }
    if (app->mode == MODE_RESULTS) {
        if (x < w * 0.5f) load_chapter(app, app->level_id, 0.0f);
        else load_chapter(app, (LevelId)((app->level_id + 1) % LEVEL_COUNT), 0.0f);
        app->mode = MODE_PLAY;
        trigger_haptic(app, 1);
        return;
    }

    // Top-right pause tap target
    if (x > w - 180.0f * sc && y < 78.0f * sc) {
        app->mode = MODE_PAUSED;
        trigger_haptic(app, 0);
        return;
    }

    for (int i = 0; i < 8; i++) {
        if (!app->touches[i].active) {
            app->touches[i] = (TouchPtr){ .id = id, .x = x, .y = y, .start_x = x, .start_y = y, .active = true, .role = 0 };
            break;
        }
    }
    update_touch_actions(app);
}

static int32_t on_input(struct android_app *android, AInputEvent *ev) {
    App *app = (App *)android->userData;
    if (!app || !app->built || AInputEvent_getType(ev) != AINPUT_EVENT_TYPE_MOTION) return 0;

    int32_t action = AMotionEvent_getAction(ev);
    int32_t kind = action & AMOTION_EVENT_ACTION_MASK;
    int32_t idx = (action & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;

    if (kind == AMOTION_EVENT_ACTION_DOWN || kind == AMOTION_EVENT_ACTION_POINTER_DOWN) {
        int32_t pid = AMotionEvent_getPointerId(ev, idx);
        handle_touch_down(app, pid, AMotionEvent_getX(ev, idx), AMotionEvent_getY(ev, idx));
    } else if (kind == AMOTION_EVENT_ACTION_UP || kind == AMOTION_EVENT_ACTION_POINTER_UP || kind == AMOTION_EVENT_ACTION_CANCEL) {
        int32_t pid = AMotionEvent_getPointerId(ev, idx);
        for (int i = 0; i < 8; i++) {
            if (app->touches[i].active && app->touches[i].id == pid) app->touches[i].active = false;
        }
        if (kind == AMOTION_EVENT_ACTION_CANCEL) {
            for (int i = 0; i < 8; i++) app->touches[i].active = false;
        }
        update_touch_actions(app);
    } else if (kind == AMOTION_EVENT_ACTION_MOVE) {
        size_t pc = AMotionEvent_getPointerCount(ev);
        for (size_t k = 0; k < pc; k++) {
            int32_t pid = AMotionEvent_getPointerId(ev, k);
            float px = AMotionEvent_getX(ev, k), py = AMotionEvent_getY(ev, k);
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
            if (!android->window) break;
            if (!app->built) build_app(app);
            else if (!app->have_surface) {
                uint32_t w = (uint32_t)ANativeWindow_getWidth(android->window);
                uint32_t h = (uint32_t)ANativeWindow_getHeight(android->window);
                if (create_vk_surface(app) && gpu_resume(app->g, app->surface, w, h)) app->have_surface = true;
            }
            app->last_t = now_s();
            break;
        case APP_CMD_TERM_WINDOW:
            if (app->g && app->have_surface) {
                if (!app->pipe_saved) save_pipe_cache(app);
                gpu_suspend(app->g);
                if (app->surface) vkDestroySurfaceKHR(gpu_raw_instance(app->g), app->surface, NULL);
                app->surface = VK_NULL_HANDLE;
                app->have_surface = false;
            }
            break;
        case APP_CMD_PAUSE:
            if (app->g && !app->pipe_saved) save_pipe_cache(app);
            break;
    }
}

static void draw_frame(App *app) {
    if (!app->built || !app->have_surface || !app->android->window) return;

    int32_t ww = ANativeWindow_getWidth(app->android->window);
    int32_t wh = ANativeWindow_getHeight(app->android->window);
    GpuInfo cur = gpu_info(app->g);
    if (ww > 0 && wh > 0 && ((uint32_t)ww != cur.width || (uint32_t)wh != cur.height)) {
        gpu_resize(app->g, (uint32_t)ww, (uint32_t)wh);
    }

    double t_now = now_s();
    float dt = MU_CLAMP((float)(t_now - app->last_t), 0.0f, 0.05f);
    app->last_t = t_now;
    app->time += dt;
    if (app->card_t > 0.0f) app->card_t = fmaxf(0.0f, app->card_t - dt);

    if (app->mode == MODE_PLAY) {
        float raw_tilt = app->touch_tilt;
        float tilt_in = (raw_tilt >= 0.0f ? 1.0f : -1.0f) * powf(fabsf(raw_tilt), 1.25f);
        bool jump_down = app->touch_hop;
        bool split_pr  = app->touch_split_req;
        app->touch_split_req = false;

        if (app->asleep && (fabsf(tilt_in) > 0.04f || jump_down || split_pr)) {
            app->asleep = false;
            world_stamp_wake(&app->world, app->ents.start_x, app->ents.start_y, 260.0f, 110.0f);
        }
        if (split_pr) {
            physics_split_all(&app->phys);
            if (app->phys.ev_split) trigger_haptic(app, 0);
        }
        app->phys.gather = app->touch_gather;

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
                    trigger_haptic(app, 0);
                }
            }
            physics_step(&app->phys, FIXED_DT);
            app->fixed_acc -= FIXED_DT;
        }

        if (app->phys.ev_merged || app->phys.ev_landed) {
            if (app->phys.ev_merged) trigger_haptic(app, 1);
            app->phys.ev_merged = app->phys.ev_landed = false;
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

        if (app->ents.ev_seed || app->ents.ev_hurt) trigger_haptic(app, 1);

        if (app->ents.game_over) {
            write_save(app);
            app->mode = MODE_RESULTS;
        } else if (app->finished) {
            app->finish_t += dt;
            if (app->finish_t > 1.85f) {
                app->run_score += app->ents.score + (int32_t)(500u * app->stage);
                int swarm = physics_total(&app->phys);
                write_save(app);
                load_stage(app, app->stage + 1u, app->run_seed, app->start_biome, 0.16f, swarm);
            }
        } else {
            app->play_time += dt;
        }

        Body *lead = physics_leader(&app->phys);
        if (lead) {
            world_stamp_wake(&app->world, lead->cx, lead->cy, 155.0f + lead->R * 1.4f, 95.0f);
            float tx = lead->cx + MU_CLAMP(lead->vx_avg * 0.24f, -180.0f, 180.0f);
            float ty = lead->cy - 56.0f + MU_CLAMP(lead->vy_avg * 0.07f, -55.0f, 55.0f);
            app->cam_x += (tx - app->cam_x) * (1.0f - expf(-6.8f * dt));
            app->cam_y += (ty - app->cam_y) * (1.0f - expf(-5.2f * dt));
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

    if (gpu_error(app->g)[0]) {
        static bool logged_err = false;
        if (!logged_err) { LOGE("gpu_error before frame: %s", gpu_error(app->g)); logged_err = true; }
    }
    if (!frame_begin(app->g)) {
        if (gpu_error(app->g)[0]) LOGE("frame_begin error: %s", gpu_error(app->g));
        return;
    }
#ifdef DAWN_PROFILE
    static double profile_log_at;
    GpuProfileResult profile_result;
    if (gpu_profile_result(app->g, &profile_result) && now_s() >= profile_log_at) {
        FrameStats stats = frame_stats(app->g);
        LOGI("profile frame=%llu cpu=%.2f gpu=%.2f waits(queue=%llu fence=%llu) scopes=%u",
             (unsigned long long)profile_result.frame_id, profile_result.frame_cpu_ms,
             profile_result.frame_gpu_ms,
             (unsigned long long)stats.waits.queue_idle_calls,
             (unsigned long long)stats.waits.frame_fence_calls, profile_result.scope_count);
        for (uint32_t i = 0; i < profile_result.scope_count; ++i) {
            GpuProfileScope *scope = &profile_result.scopes[i];
            LOGI("profile scope=%s cpu=%.2f gpu=%.2f valid=%d", scope->name,
                 scope->cpu_ms, scope->gpu_ms, scope->gpu_valid ? 1 : 0);
        }
        profile_log_at = now_s() + 1.0;
    }
#endif
    GpuInfo info = gpu_info(app->g);
    world_upload_wake(app->g, &app->world);

    uint32_t slot = app->frame_idx++ % FRAMES_IN_FLIGHT;
    uint8_t *base = app->frame_ptrs[slot];
    Buffer fbuf = app->frame_bufs[slot];

    FrameData *fd = (FrameData *)(base + FD_OFF);
    SpriteRec *sp = (SpriteRec *)(base + SP_OFF);
    BlobVert  *bv = (BlobVert  *)(base + BL_OFF);
    memset(fd, 0, sizeof *fd);

    float base_scale = fminf((float)info.height / DESIGN_H, (float)info.width / MIN_VIEW_W);
    float scale = base_scale * app->cam_zoom;
    float view_w = (float)info.width / scale;
    float view_h = (float)info.height / scale;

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
    for (int c = 0; c < 3; c++) memcpy(fd->water_col[c], app->world.theme.water_col[c], 12);
    fd->water_count = app->phys.water_count;
    for (uint32_t wi = 0; wi < app->phys.water_count && wi < 8u; wi++) {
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
    fd->mirror_samp  = sampler_id(app->g, app->samp_rep);
    fd->font_id      = image_sampled_id(app->g, app->as.font_img);

    uint32_t bv_cnt = 0, face_cnt = 0;
    uint32_t sp_bg0 = 0, sp_bg1 = 0, sp_play0 = 0, sp_play1 = 0;
    uint32_t sp_uis0 = 0, sp_uis1 = 0, sp_uit0 = 0, sp_uit1 = 0;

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
    sp_play1 += face_cnt;

    // UI sprites bucket vs UI text bucket (keeps texture binding 100% uniform per draw on Mali!)
    sp_uis0 = sp_play1; sp_uis1 = sp_uis0;
    float ui_w = (float)info.width, ui_h = (float)info.height;
    float sc_ui = MU_CLAMP(ui_h / 720.0f, 0.7f, 1.8f);

    if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_seed"), 42.0f * sc_ui, 38.0f * sc_ui, 26.0f * sc_ui, 1, 1, 1, 0.95f);
        ui_sprite(sp, &sp_uis1, MAX_SPRITES, assets_find(&app->as, "hud_glimmer"), 162.0f * sc_ui, 38.0f * sc_ui, 26.0f * sc_ui, 1, 1, 1, 0.95f);

        // Translucent touch pads when playing
        if (app->mode == MODE_PLAY) {
            const AtlasSprite *sp_glow = assets_find(&app->as, "soft_glow");
            const AtlasSprite *sp_hop  = assets_find(&app->as, "icon_hop");
            const AtlasSprite *sp_spl  = assets_find(&app->as, "icon_split");
            const AtlasSprite *sp_gth  = assets_find(&app->as, "icon_gather");
            const AtlasSprite *sp_tlt  = assets_find(&app->as, "icon_tilt");

            float pad_x = (165.0f + app->touch_tilt * 32.0f) * sc_ui, pad_y = ui_h - 92.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, 165.0f * sc_ui, pad_y, 170.0f * sc_ui, 0.45f, 0.55f, 0.85f, 0.24f);
            ui_sprite_rot(sp, &sp_uis1, MAX_SPRITES, sp_tlt, pad_x, pad_y, 52.0f * sc_ui, app->touch_tilt * 0.4f, 0.95f, 0.96f, 1.0f, 0.72f);

            float hop_x = ui_w - 96.0f * sc_ui, hop_y = ui_h - 98.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, hop_x, hop_y, (140.0f + app->phys.charge * 36.0f) * sc_ui, 1.0f, 0.85f, 0.45f, app->touch_hop ? 0.52f : 0.28f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_hop, hop_x, hop_y, 56.0f * sc_ui, 1.0f, 0.95f, 0.85f, app->touch_hop ? 0.95f : 0.72f);

            float gath_x = ui_w - 210.0f * sc_ui, gath_y = ui_h - 84.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, gath_x, gath_y, 96.0f * sc_ui, 0.55f, 0.92f, 0.88f, app->touch_gather ? 0.48f : 0.22f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_gth, gath_x, gath_y, 38.0f * sc_ui, 0.9f, 0.98f, 0.96f, app->touch_gather ? 0.95f : 0.68f);

            float spl_x = ui_w - 182.0f * sc_ui, spl_y = ui_h - 190.0f * sc_ui;
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_glow, spl_x, spl_y, 96.0f * sc_ui, 0.72f, 0.68f, 1.0f, 0.22f);
            ui_sprite(sp, &sp_uis1, MAX_SPRITES, sp_spl, spl_x, spl_y, 38.0f * sc_ui, 0.95f, 0.92f, 1.0f, 0.68f);
        }
    }

    sp_uit0 = sp_uis1; sp_uit1 = sp_uit0;
    char hud[128];
    int32_t total_score = app->run_score + app->ents.score;
    if (app->mode == MODE_PLAY || app->mode == MODE_PAUSED) {
        snprintf(hud, sizeof hud, "%d / %d", app->ents.got_seeds, app->ents.total_seeds);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 66.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.98f, 0.95f, 0.86f, 0.95f, true);
        snprintf(hud, sizeof hud, "%d / %d", app->ents.got_glims, app->ents.total_glims);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, 186.0f * sc_ui, 24.0f * sc_ui, 24.0f * sc_ui, -1, 0.80f, 0.97f, 0.95f, 0.95f, true);

        if (app->ents.combo > 1) {
            snprintf(hud, sizeof hud, "Stage %u   |   %d  (x%d)", app->stage, total_score, app->ents.combo);
        } else {
            snprintf(hud, sizeof hud, "Stage %u   |   %d", app->stage, total_score);
        }
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, 24.0f * sc_ui, 22.0f * sc_ui, 0, 0.98f, 0.94f, 0.82f, 0.94f, true);

        snprintf(hud, sizeof hud, "%s  Dawn %d%%  ||", app->ents.shield ? "*" : "o", (int)(app->dawn * 100.0f + 0.5f));
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w - 30.0f * sc_ui, 24.0f * sc_ui, 22.0f * sc_ui, 1, 1.0f, 0.92f, 0.72f, 0.92f, true);

        if (app->card_t > 0.0f) {
            float fade = MU_CLAMP(app->card_t, 0.0f, 1.0f);
            snprintf(hud, sizeof hud, "Stage %u  -  %s", app->stage, app->world.theme.name);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, 84.0f * sc_ui, 38.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, fade, true);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, app->world.theme.subtitle, ui_w * 0.5f, 128.0f * sc_ui, 20.0f * sc_ui, 0, 0.88f, 0.84f, 0.96f, fade * 0.85f, true);
        }
        if (app->asleep) {
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Slide Left to Tilt   |   Hold Right Orb to Hop",
                    ui_w * 0.5f, ui_h - 90.0f * sc_ui, 19.0f * sc_ui, 0, 0.95f, 0.92f, 0.88f, 0.85f, true);
        }
    }
    if (app->mode == MODE_TITLE) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "DAWNLINGS", ui_w * 0.5f, ui_h * 0.25f, 76.0f * sc_ui, 0, 1.0f, 0.95f, 0.84f, 0.98f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, app->world.theme.name, ui_w * 0.5f, ui_h * 0.39f, 30.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.92f, true);
        if (app->best_stage > 0) {
            snprintf(hud, sizeof hud, "Best Stage %u   |   High Score %d", app->best_stage, app->best_score);
            ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.46f, 20.0f * sc_ui, 0, 0.92f, 0.90f, 0.96f, 0.85f, true);
        }
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap to Begin Endless Dawn", ui_w * 0.5f, ui_h * 0.56f, 26.0f * sc_ui, 0, 1.0f, 0.86f, 0.58f, 0.80f + 0.2f * sinf(app->time * 3.5f), true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Lantern Glade      |      Pearl Tides      |      Starlight Spire",
                ui_w * 0.5f, ui_h - 94.0f * sc_ui, 20.0f * sc_ui, 0, 0.88f, 0.86f, 0.94f, 0.90f, true);
    } else if (app->mode == MODE_PAUSED) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "PAUSED", ui_w * 0.5f, ui_h * 0.26f, 54.0f * sc_ui, 0, 1.0f, 0.96f, 0.88f, 0.98f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Top to Resume   |   Tap Mid for New Seed",
                ui_w * 0.5f, ui_h * 0.48f, 22.0f * sc_ui, 0, 0.92f, 0.92f, 0.98f, 0.92f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Lantern Glade      |      Pearl Tides      |      Starlight Spire",
                ui_w * 0.5f, ui_h * 0.72f, 22.0f * sc_ui, 0, 0.85f, 0.92f, 1.0f, 0.90f, true);
    } else if (app->mode == MODE_RESULTS) {
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "LANTERN EXTINGUISHED", ui_w * 0.5f, ui_h * 0.30f, 50.0f * sc_ui, 0, 1.0f, 0.88f, 0.72f, 0.98f, true);
        snprintf(hud, sizeof hud, "Stage %u   |   Score %d   |   Best %d", app->stage, total_score, app->best_score);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, hud, ui_w * 0.5f, ui_h * 0.46f, 24.0f * sc_ui, 0, 0.98f, 0.96f, 0.92f, 0.95f, true);
        ui_text(&app->as, sp, &sp_uit1, MAX_SPRITES, "Tap Anywhere for New Endless Run",
                ui_w * 0.5f, ui_h * 0.62f, 24.0f * sc_ui, 0, 0.82f, 0.92f, 1.0f, 0.94f, true);
    }

    Range fd_rng = RANGE_AT(fbuf, FD_OFF, sizeof(FrameData));
    Range sp_rng = RANGE_AT(fbuf, SP_OFF, SP_SIZE_ALN);
    Range bl_rng = RANGE_AT(fbuf, BL_OFF, BL_SIZE_ALN);

    typedef struct ALIGNAS(16) MobilePush {
        float    extra[4];
        uint32_t u0, u1, u2, u3;
    } MobilePush;

    // ---- PASS 1: SCENE ----
    PROFILE_BEGIN(app->g, "scene");
    Pass *p = begin_pass(app->g, &(PassDesc){
        .name = "scene",
        .pipe = app->pipe_sky,
        .state = app->st_opaque,
        .width = MU_MAX(info.width >> 1, 1u), .height = MU_MAX(info.height >> 1, 1u),
        .colors = { attach_clear(app->color_rt, 0, 0, 0, 1) },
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
        .buffers = {
            use_uniform_read(fd_rng, STAGE_VERTEX | STAGE_FRAGMENT),
            use_storage_buffer(sp_rng, ACC_READ, STAGE_VERTEX),
            use_storage_buffer(bl_rng, ACC_READ, STAGE_VERTEX),
        },
        .buffer_count = 3,
    });
    bind_uniform_buffer(p, fd_rng);
    bind_storage_buffer(p, sp_rng);

    MobilePush mp = {0};
    draw(p, BYTE_SPAN(mp), 3, 1);

    set_state(p, app->st_premul);
    bind_pipe(p, app->pipe_back);
    draw(p, BYTE_SPAN(mp), 3, 1);

    if (sp_bg1 > sp_bg0) {
        MobilePush p_bg = { .extra = { 0.78f, 0, 0, 0 }, .u2 = sp_bg0 * (uint32_t)sizeof(SpriteRec) };
        set_state(p, app->st_premul);
        bind_pipe(p, app->pipe_sprite);
        draw(p, BYTE_SPAN(p_bg), 6, sp_bg1 - sp_bg0);
    }

    set_state(p, app->st_premul);
    bind_pipe(p, app->pipe_terrain);
    draw(p, BYTE_SPAN(mp), 3, 1);

    if (sp_play1 > sp_play0) {
        MobilePush p_pl = { .extra = { 1.0f, 0, 0, 0 }, .u2 = sp_play0 * (uint32_t)sizeof(SpriteRec) };
        set_state(p, app->st_premul);
        bind_pipe(p, app->pipe_sprite);
        draw(p, BYTE_SPAN(p_pl), 6, sp_play1 - sp_play0);
    }

    if (bv_cnt > 0) {
        bind_storage_buffer(p, bl_rng);
        set_state(p, app->st_premul);
        bind_pipe(p, app->pipe_blob);
        draw(p, BYTE_SPAN(mp), bv_cnt, 1);
    }

    set_state(p, app->st_premul);
    bind_pipe(p, app->pipe_water);
    draw(p, BYTE_SPAN(mp), 3, 1);
    end_pass(p);
    PROFILE_END(app->g);

    // ---- PASS 2: BLOOM PYRAMID ----
    PROFILE_BEGIN(app->g, "bloom");
    uint32_t bloom_levels = MU_MIN(BLOOM_LEVELS, 32u - mu_leading_zeroes_u32(MU_MAX(MU_MAX(info.width, info.height) >> 1, 1u)));
    for (uint32_t i = 0; i < bloom_levels; i++) {
        ImageSub src = i ? SUB_MIP(app->bloom_rt, (uint16_t)(i - 1u), 1) : SUB(app->color_rt);
        uint32_t source_shift = i ? i : 1u;
        uint32_t sw = MU_MAX(info.width >> source_shift, 1u);
        uint32_t sh = MU_MAX(info.height >> source_shift, 1u);
        /* bloom_rt is frame_shift 1, so mip i is half the frame shifted by i */
        uint32_t tw = MU_MAX(info.width >> (i + 1), 1u), th = MU_MAX(info.height >> (i + 1), 1u);
        MobilePush bp = {
            .extra = { 1.0f / (float)sw, 1.0f / (float)sh, 1.05f, 0.45f },
            .u0 = image_sub_sampled_id(app->g, src),
            .u1 = fd->linear_samp,
        };
        p = begin_pass(app->g, &(PassDesc){
            .name = i ? "bloom_down" : "bloom_pre",
            .pipe = i ? app->pipe_down : app->pipe_prefilter,
            .state = app->st_opaque,
            .width = tw, .height = th,
            .colors = { attach_sub(SUB_MIP(app->bloom_rt, (uint16_t)i, 1), CLEAR, STORE) },
            .color_count = 1,
            .images = { use_image(src, ACC_READ, IMAGE_SAMPLED, STAGE_FRAGMENT) },
            .image_count = 1,
        });
        draw(p, BYTE_SPAN(bp), 3, 1);
        end_pass(p);
    }
    for (int i = (int)bloom_levels - 1; i > 0; i--) {
        ImageSub src = SUB_MIP(app->bloom_rt, (uint16_t)i, 1);
        MobilePush bp = {
            .extra = { 1.0f / (float)MU_MAX(info.width >> (i + 1), 1u), 1.0f / (float)MU_MAX(info.height >> (i + 1), 1u), 0, 0 },
            .u0 = image_sub_sampled_id(app->g, src),
            .u1 = fd->linear_samp,
        };
        p = begin_pass(app->g, &(PassDesc){
            .name = "bloom_up",
            .pipe = app->pipe_up,
            .state = app->st_add,
            /* target is mip i-1: half the frame shifted by i */
            .width = MU_MAX(info.width >> i, 1u),
            .height = MU_MAX(info.height >> i, 1u),
            .colors = { attach_sub(SUB_MIP(app->bloom_rt, (uint16_t)(i - 1), 1), LOAD, STORE) },
            .color_count = 1,
            .images = { use_image(src, ACC_READ, IMAGE_SAMPLED, STAGE_FRAGMENT) },
            .image_count = 1,
        });
        draw(p, BYTE_SPAN(bp), 3, 1);
        end_pass(p);
    }
    PROFILE_END(app->g);

    // ---- PASS 3: COMPOSITE + UI OVERLAY ----
    PROFILE_BEGIN(app->g, "composite");
    Format ffmt = frame_format(app->g);
    uint32_t is_srgb = (ffmt == FMT_RGBA8_SRGB || ffmt == FMT_BGRA8_SRGB) ? 1u : 0u;
    MobilePush cp = {
        .extra = { 0.28f, 0, 0, 0 },
        .u0 = image_sampled_id(app->g, app->color_rt),
        .u1 = image_sub_sampled_id(app->g, SUB(app->bloom_rt)),
        .u2 = is_srgb,
    };
    p = begin_pass(app->g, &(PassDesc){
        .name = "composite",
        .pipe = app->pipe_comp,
        .state = app->st_opaque,
        .width = info.width, .height = info.height,
        .colors = { attach_write(frame_image(app->g)) },
        .color_count = 1,
        .images = {
            use_sampled(app->color_rt), use_sampled(app->bloom_rt), use_sampled(app->as.paper_img),
            use_sampled(app->as.atlas_img), use_sampled(app->as.font_img),
        },
        .image_count = 5,
        .buffers = {
            use_uniform_read(fd_rng, STAGE_VERTEX | STAGE_FRAGMENT),
            use_storage_buffer(sp_rng, ACC_READ, STAGE_VERTEX),
        },
        .buffer_count = 2,
    });
    bind_uniform_buffer(p, fd_rng);
    bind_storage_buffer(p, sp_rng);
    draw(p, BYTE_SPAN(cp), 3, 1);

    if (sp_uis1 > sp_uis0) {
        MobilePush up = { .u0 = 1u, .u1 = 0u, .u2 = sp_uis0 * (uint32_t)sizeof(SpriteRec) };
        set_state(p, app->st_premul);
        bind_pipe(p, app->pipe_sprite);
        draw(p, BYTE_SPAN(up), 6, sp_uis1 - sp_uis0);
    }
    if (sp_uit1 > sp_uit0) {
        MobilePush up = { .u0 = 1u, .u1 = 1u, .u2 = sp_uit0 * (uint32_t)sizeof(SpriteRec) };
        set_state(p, app->st_premul);
        bind_pipe(p, app->pipe_sprite);
        draw(p, BYTE_SPAN(up), 6, sp_uit1 - sp_uit0);
    }
    end_pass(p);
    PROFILE_END(app->g);
    frame_end(app->g);
    if (gpu_error(app->g)[0]) {
        static bool logged_post = false;
        if (!logged_post) { LOGE("gpu_error after frame: %s", gpu_error(app->g)); logged_post = true; }
    }
}

void android_main(struct android_app *android) {
    App *app = calloc(1, sizeof *app);
    app->android = android;
    android->userData = app;
    android->onAppCmd = on_cmd;
    android->onInputEvent = on_input;

    while (!android->destroyRequested) {
        int events;
        struct android_poll_source *src;
        int wait_ms = (app->built && app->have_surface && android->window) ? 0 : 16;
        while (ALooper_pollOnce(wait_ms, NULL, &events, (void **)&src) >= 0) {
            if (src) src->process(android, src);
            if (android->destroyRequested) goto done;
            wait_ms = 0;
        }
        draw_frame(app);
    }
done:
    if (app->g) {
        gpu_wait_idle(app->g);
        if (!app->pipe_saved) save_pipe_cache(app);
        world_free(app->g, &app->world);
        for (uint32_t i = 0; i < FRAMES_IN_FLIGHT; i++) buffer_destroy(app->g, app->frame_bufs[i]);
        gpu_destroy(app->g);
    }
    free(app);
}
