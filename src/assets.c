#include "dawn.h"

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#ifndef DAWN_MOBILE
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/asset_manager.h>
static AAssetManager *g_asset_mgr = NULL;
void assets_set_android_manager(void *mgr) { g_asset_mgr = (AAssetManager *)mgr; }

static uint8_t *load_file_bytes(const char *path, size_t *out_sz) {
    if (g_asset_mgr) {
        AAsset *a = AAssetManager_open(g_asset_mgr, path, AASSET_MODE_BUFFER);
        if (a) {
            off_t len = AAsset_getLength(a);
            uint8_t *buf = (uint8_t *)malloc((size_t)len + 1u);
            if (buf) {
                AAsset_read(a, buf, (size_t)len);
                buf[len] = '\0';
                *out_sz = (size_t)len;
            }
            AAsset_close(a);
            if (buf) return buf;
        }
    }
    return NULL;
}
#else
void assets_set_android_manager(void *mgr) { (void)mgr; }
static uint8_t *load_file_bytes(const char *path, size_t *out_sz) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)len + 1u);
    if (buf) {
        *out_sz = fread(buf, 1, (size_t)len, f);
        buf[*out_sz] = '\0';
    }
    fclose(f);
    return buf;
}
#endif

static Image upload_png(Gpu *g, const char *path, uint32_t *out_w, uint32_t *out_h) {
    size_t sz = 0;
    uint8_t *bytes = load_file_bytes(path, &sz);
    int w = 0, h = 0, ch = 0;
    uint8_t *px = bytes ? stbi_load_from_memory(bytes, (int)sz, &w, &h, &ch, 4) : NULL;
    free(bytes);
    if (!px) {
        fprintf(stderr, "dawnlings: failed to load %s\n", path);
        exit(1);
    }
    Image img = image_create(g, &(ImageDesc){
        .name   = path,
        .width  = (uint32_t)w,
        .height = (uint32_t)h,
        .format = FMT_RGBA8_UNORM,
        .usage  = IMG_SAMPLED | IMG_XFER_DST,
    });
    if (!HANDLE_VALID(img)) {
        fprintf(stderr, "dawnlings: image_create failed for %s\n", path);
        stbi_image_free(px);
        exit(1);
    }
    /* vk_mobile rejects image creation inside an open upload batch, so the
     * image is created first and the transfer gets its own batch. */
    Upload *u = dawn_upload_begin(g);
    dawn_upload_image(u, SUB(img), px, (uint64_t)(w * h * 4));
    dawn_upload_end(g, u);
    stbi_image_free(px);
    if (out_w) *out_w = (uint32_t)w;
    if (out_h) *out_h = (uint32_t)h;
    return img;
}

void assets_load(Gpu *g, Assets *a) {
    memset(a, 0, sizeof *a);
    a->atlas_img = upload_png(g, "art/atlas.png", &a->atlas_w, &a->atlas_h);
    a->paper_img = upload_png(g, "art/paper.png", NULL, NULL);
    a->marks_img = upload_png(g, "art/marks.png", NULL, NULL);
    a->font_img  = upload_png(g, "art/font.png", NULL, NULL);

    size_t asz = 0;
    uint8_t *abuf = load_file_bytes("art/atlas.txt", &asz);
    if (!abuf) { fprintf(stderr, "dawnlings: missing art/atlas.txt\n"); exit(1); }
    char *p = (char *)abuf;
    uint32_t aw = 0, ah = 0, cnt = 0;
    int off = 0;
    if (sscanf(p, "%u %u %u%n", &aw, &ah, &cnt, &off) != 3) {
        fprintf(stderr, "dawnlings: malformed art/atlas.txt\n");
        exit(1);
    }
    p += off;
    for (uint32_t i = 0; i < cnt && i < MAX_ATLAS_SPRITES; i++) {
        AtlasSprite *s = &a->sprites[a->sprite_count];
        int step = 0;
        if (sscanf(p, "%31s %f %f %f %f %f %f %f %f%n",
                   s->name, &s->u0, &s->v0, &s->u1, &s->v1,
                   &s->w, &s->h, &s->ax, &s->ay, &step) == 9) {
            a->sprite_count++;
            p += step;
        }
    }
    free(abuf);

    size_t fsz = 0;
    uint8_t *fbuf = load_file_bytes("art/font.txt", &fsz);
    if (!fbuf) { fprintf(stderr, "dawnlings: missing art/font.txt\n"); exit(1); }
    p = (char *)fbuf;
    uint32_t fw = 0, fh = 0, gcnt = 0;
    off = 0;
    if (sscanf(p, "%u %u %f %u%n", &fw, &fh, &a->font_size, &gcnt, &off) != 4) {
        fprintf(stderr, "dawnlings: malformed art/font.txt\n");
        exit(1);
    }
    p += off;
    for (uint32_t i = 0; i < gcnt; i++) {
        uint32_t code = 0;
        GlyphInfo gi = {0};
        int step = 0;
        if (sscanf(p, "%u %f %f %f %f %f %f %f %f %f%n",
                   &code, &gi.u0, &gi.v0, &gi.u1, &gi.v1,
                   &gi.w, &gi.h, &gi.bx, &gi.by, &gi.adv, &step) == 10 && code < MAX_GLYPHS) {
            gi.valid = true;
            a->glyphs[code] = gi;
            p += step;
        }
    }
    free(fbuf);
}

const AtlasSprite *assets_find(const Assets *a, const char *name) {
    for (uint32_t i = 0; i < a->sprite_count; i++) {
        if (strcmp(a->sprites[i].name, name) == 0) return &a->sprites[i];
    }
    return &a->sprites[0];
}
