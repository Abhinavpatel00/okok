/*
 * mobile.c — Dawnlings Android entry point & vk_mobile renderer
 */

#ifndef VK_USE_PLATFORM_ANDROID_KHR
#define VK_USE_PLATFORM_ANDROID_KHR
#endif
#include <android/input.h>
#include <android/log.h>
#include <android_native_app_glue.h>
#include <jni.h>
#include <time.h>
#include <vulkan/vulkan.h>

#include "dawnlings.h"
#include "spirv.h"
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
