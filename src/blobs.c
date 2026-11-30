#include "dawn.h"

#include <math.h>
#include <string.h>

#include "mu/mu_macros.h"

#define BLOB_SUB  4
#define BLOB_SKIN 4.4f

static void hex_to_lin(const char *hex, float out[3]) {
    unsigned int r = 0, g = 0, b = 0;
    if (hex[0] == '#') hex++;
    if (strlen(hex) >= 6) {
        for (int i = 0; i < 6; i++) {
            char c = hex[i];
            unsigned v = (c >= '0' && c <= '9') ? (unsigned)(c - '0') :
                         (c >= 'a' && c <= 'f') ? (unsigned)(c - 'a' + 10) :
                         (c >= 'A' && c <= 'F') ? (unsigned)(c - 'A' + 10) : 0u;
            if (i < 2) r = (r << 4) | v;
            else if (i < 4) g = (g << 4) | v;
            else b = (b << 4) | v;
        }
    }
    float sr = (float)r / 255.0f, sg = (float)g / 255.0f, sb = (float)b / 255.0f;
    out[0] = sr <= 0.04045f ? sr / 12.92f : powf((sr + 0.055f) / 1.055f, 2.4f);
    out[1] = sg <= 0.04045f ? sg / 12.92f : powf((sg + 0.055f) / 1.055f, 2.4f);
    out[2] = sb <= 0.04045f ? sb / 12.92f : powf((sb + 0.055f) / 1.055f, 2.4f);
}

static void emit_sprite_face(SpriteRec *arr, uint32_t *cnt, uint32_t max_cnt,
                             const AtlasSprite *sp, float x, float y, float w, float h,
                             float rot, float r, float g, float b, float a) {
    if (*cnt >= max_cnt || !sp) return;
    arr[(*cnt)++] = (SpriteRec){
        .pos_size   = { x, y, w, h },
        .anchor_rot = { sp->ax, sp->ay, rot, 0.0f },
        .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
        .color      = { r, g, b, a },
        .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
    };
}

static BlobVisState *find_or_add_state(Blobs *b, uint32_t body_id, float cx, float cy) {
    for (uint32_t i = 0; i < b->count; i++) {
        if (b->states[i].body_id == body_id) {
            b->states[i].seen_frame = b->frame;
            return &b->states[i];
        }
    }
    if (b->count >= MAX_BODIES) return &b->states[0];
    BlobVisState *s = &b->states[b->count++];
    memset(s, 0, sizeof *s);
    s->body_id    = body_id;
    s->seen_frame = b->frame;
    s->tx = cx; s->ty = cy - 26.0f;
    s->ax = cx; s->ay = cy - 16.0f;
    s->blink = 2.0f + (float)(body_id % 5) * 0.7f;
    return s;
}

void blobs_init(Blobs *b) {
    memset(b, 0, sizeof *b);
}

void blobs_update_and_build(Blobs *b, const Physics *ph, const World *w, const Assets *as,
                            float alpha, float dt, float time, float form_k, bool asleep,
                            BlobVert *out_verts, uint32_t *out_vert_count, uint32_t max_verts,
                            SpriteRec *out_faces, uint32_t *out_face_count, uint32_t max_faces) {
    (void)w;
    b->frame++;
    uint32_t vc = 0, fc = 0;

    float ink_col[3];
    hex_to_lin("#241638", ink_col);

    static const char *const AWAKE_TOP[3] = { "#FFE7A0", "#FFE08C", "#FFD9A0" };
    static const char *const AWAKE_BOT[3] = { "#FF926E", "#FF8478", "#FF7C93" };

    const AtlasSprite *sp_eye_open  = assets_find(as, "eye_open");
    const AtlasSprite *sp_eye_sleep = assets_find(as, "eye_sleep");
    const AtlasSprite *sp_eye_brace = assets_find(as, "eye_brace");
    const AtlasSprite *sp_cheek     = assets_find(as, "cheek");
    const AtlasSprite *sp_mouth_sm  = assets_find(as, "mouth_smile");
    const AtlasSprite *sp_mouth_o   = assets_find(as, "mouth_o");
    const AtlasSprite *sp_glow      = assets_find(as, "soft_glow");
    const AtlasSprite *sp_petal     = assets_find(as, "spark_petal");

    for (uint32_t bi = 0; bi < ph->body_count; bi++) {
        const Body *bd = &ph->bodies[bi];
        if (bd->dead) continue;

        float bx_c = bd->pcx + (bd->cx - bd->pcx) * alpha;
        float by_c = bd->pcy + (bd->cy - bd->pcy) * alpha;
        BlobVisState *vs = find_or_add_state(b, bd->id, bx_c, by_c);

        // Smooth spline perimeter from physics ring
        float sx[MAX_BODY_VERTS * BLOB_SUB];
        float sy[MAX_BODY_VERTS * BLOB_SUB];
        int n = bd->n;
        int m = n * BLOB_SUB;
        for (int i = 0; i < n; i++) {
            int i0 = (i - 1 + n) % n, i2 = (i + 1) % n, i3 = (i + 2) % n;
            float x0 = bd->ox[i0] + (bd->px[i0] - bd->ox[i0]) * alpha;
            float y0 = bd->oy[i0] + (bd->py[i0] - bd->oy[i0]) * alpha;
            float x1 = bd->ox[i]  + (bd->px[i]  - bd->ox[i])  * alpha;
            float y1 = bd->oy[i]  + (bd->py[i]  - bd->oy[i])  * alpha;
            float x2 = bd->ox[i2] + (bd->px[i2] - bd->ox[i2]) * alpha;
            float y2 = bd->oy[i2] + (bd->py[i2] - bd->oy[i2]) * alpha;
            float x3 = bd->ox[i3] + (bd->px[i3] - bd->ox[i3]) * alpha;
            float y3 = bd->oy[i3] + (bd->py[i3] - bd->oy[i3]) * alpha;
            for (int j = 0; j < BLOB_SUB; j++) {
                float t = (float)j / (float)BLOB_SUB;
                float t2 = t * t, t3 = t2 * t;
                float a = -0.5f * t3 + t2 - 0.5f * t;
                float c =  1.5f * t3 - 2.5f * t2 + 1.0f;
                float d = -1.5f * t3 + 2.0f * t2 + 0.5f * t;
                float e =  0.5f * t3 - 0.5f * t2;
                int idx = i * BLOB_SUB + j;
                sx[idx] = a * x0 + c * x1 + d * x2 + e * x3;
                sy[idx] = a * y0 + c * y1 + d * y2 + e * y3;
            }
        }

        // Apply springy visual squash/stretch & grounded flat belly
        float sq_total = MU_CLAMP(bd->sq + bd->squash * 0.45f, -0.45f, 0.55f);
        float stretch_x = 1.0f + sq_total * 0.42f;
        float stretch_y = 1.0f - sq_total * 0.34f;
        for (int k = 0; k < m; k++) {
            float dx = sx[k] - bx_c;
            float dy = sy[k] - by_c;
            sx[k] = bx_c + dx * stretch_x;
            sy[k] = by_c + dy * stretch_y;
        }

        // Choose colour palette based on sleep / wet / form
        float top[3], bot[3];
        if (asleep) {
            hex_to_lin("#EAE4FA", top);
            hex_to_lin("#9F8FD4", bot);
        } else {
            uint32_t pal_i = bd->id % 3u;
            hex_to_lin(AWAKE_TOP[pal_i], top);
            hex_to_lin(AWAKE_BOT[pal_i], bot);
        }
        if (bd->wet > 0.05f) {
            float wt[3], wb[3];
            hex_to_lin("#FFA8C4", wt); hex_to_lin("#E2548E", wb);
            for (int c = 0; c < 3; c++) {
                top[c] += (wt[c] - top[c]) * bd->wet;
                bot[c] += (wb[c] - bot[c]) * bd->wet;
            }
        }
        float ember_glow = 0.0f;
        if (ph->form != FORM_NONE && ph->morph > 0.01f) {
            float ft[3], fb[3];
            if (ph->form == FORM_PUFF) { hex_to_lin("#FAF8FF", ft); hex_to_lin("#9ED4F0", fb); }
            else if (ph->form == FORM_STONE) { hex_to_lin("#CFCBE0", ft); hex_to_lin("#7E75A8", fb); }
            else { hex_to_lin("#FFE074", ft); hex_to_lin("#F0643C", fb); ember_glow = ph->morph; }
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
                int kn = (k + 1) % m;
                out_verts[vc++] = (BlobVert){
                    { bx_c, by_c, 0.5f, 0.5f },
                    { 0.0f, 0.0f, 0.0f, seed },
                    { top[0], top[1], top[2], 0.0f },
                    { bot[0], bot[1], bot[2], ember_glow }
                };
                float g1x = (sx[k] - bx_c) * invR, g1y = (sy[k] - by_c) * invR;
                out_verts[vc++] = (BlobVert){
                    { sx[k], sy[k], 0.5f + g1x * 0.5f, 0.5f + g1y * 0.5f },
                    { g1x, g1y, 1.0f, seed },
                    { top[0], top[1], top[2], 0.0f },
                    { bot[0], bot[1], bot[2], ember_glow }
                };
                float g2x = (sx[kn] - bx_c) * invR, g2y = (sy[kn] - by_c) * invR;
                out_verts[vc++] = (BlobVert){
                    { sx[kn], sy[kn], 0.5f + g2x * 0.5f, 0.5f + g2y * 0.5f },
                    { g2x, g2y, 1.0f, seed },
                    { top[0], top[1], top[2], 0.0f },
                    { bot[0], bot[1], bot[2], ember_glow }
                };
            }
        }

        // 2. Emit plum-ink contour ribbon (m quads = m * 6 vertices)
        float half_w = 2.1f + 0.55f * sqrtf((float)bd->count);
        if (vc + (uint32_t)m * 6u <= max_verts) {
            for (int k = 0; k < m; k++) {
                int kp = (k - 1 + m) % m;
                int kn = (k + 1) % m;
                int knn = (k + 2) % m;
                float t1x = sx[kn] - sx[kp], t1y = sy[kn] - sy[kp];
                float l1 = fmaxf(hypotf(t1x, t1y), 1e-4f);
                t1x /= l1; t1y /= l1;
                float n1x = -t1y, n1y = t1x;

                float t2x = sx[knn] - sx[k], t2y = sy[knn] - sy[k];
                float l2 = fmaxf(hypotf(t2x, t2y), 1e-4f);
                t2x /= l2; t2y /= l2;
                float n2x = -t2y, n2y = t2x;

                BlobVert a0 = { { sx[k]  + n1x * half_w, sy[k]  + n1y * half_w, 0, 0 }, { 0, 0,  1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert a1 = { { sx[k]  - n1x * half_w, sy[k]  - n1y * half_w, 0, 0 }, { 0, 0, -1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert b0 = { { sx[kn] + n2x * half_w, sy[kn] + n2y * half_w, 0, 0 }, { 0, 0,  1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert b1 = { { sx[kn] - n2x * half_w, sy[kn] - n2y * half_w, 0, 0 }, { 0, 0, -1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                out_verts[vc++] = a0; out_verts[vc++] = a1; out_verts[vc++] = b0;
                out_verts[vc++] = a1; out_verts[vc++] = b1; out_verts[vc++] = b0;
            }
        }

        // 3. Spring-animated Dewdrop Lantern Stalk always gracefully upright on the crown
        float crown_ang = -PI_F * 0.5f + MU_CLAMP(bd->vx_avg * 0.00055f + ph->tilt * 0.45f, -0.55f, 0.55f);
        float root_x = bx_c + cosf(crown_ang) * bd->R * 0.78f;
        float root_y = by_c + sinf(crown_ang) * bd->R * 0.78f * stretch_y;
        float stalk_len = 16.0f + 5.5f * sqrtf((float)bd->count);
        float want_tx = root_x + cosf(crown_ang - 0.25f) * stalk_len - bd->vx_avg * 0.025f;
        float want_ty = root_y + sinf(crown_ang - 0.25f) * stalk_len;
        vs->tvx += ((want_tx - vs->tx) * 140.0f - vs->tvx * 11.0f) * dt;
        vs->tvy += ((want_ty - vs->ty) * 140.0f - vs->tvy * 11.0f) * dt;
        vs->tx += vs->tvx * dt;
        vs->ty += vs->tvy * dt;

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
                float dx = st_pts[s + 1][0] - st_pts[s][0], dy = st_pts[s + 1][1] - st_pts[s][1];
                float l = fmaxf(hypotf(dx, dy), 1e-4f);
                float nx = -dy / l * 1.65f, ny = dx / l * 1.65f;
                BlobVert a0 = { { st_pts[s][0]     + nx, st_pts[s][1]     + ny, 0, 0 }, { 0, 0,  1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert a1 = { { st_pts[s][0]     - nx, st_pts[s][1]     - ny, 0, 0 }, { 0, 0, -1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert b0 = { { st_pts[s + 1][0] + nx, st_pts[s + 1][1] + ny, 0, 0 }, { 0, 0,  1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                BlobVert b1 = { { st_pts[s + 1][0] - nx, st_pts[s + 1][1] - ny, 0, 0 }, { 0, 0, -1.0f, seed }, { ink_col[0], ink_col[1], ink_col[2], 1.0f }, { 0, 0, 0, 0 } };
                out_verts[vc++] = a0; out_verts[vc++] = a1; out_verts[vc++] = b0;
                out_verts[vc++] = a1; out_verts[vc++] = b1; out_verts[vc++] = b0;
            }
        }

        // Glowing Dewdrop Lantern Bud at stalk tip
        float lr = 1.0f, lg = 0.88f, lb = 0.50f;
        if (ph->form == FORM_PUFF)       { lr = 0.65f; lg = 0.92f; lb = 1.0f; }
        else if (ph->form == FORM_STONE) { lr = 0.78f; lg = 0.72f; lb = 0.98f; }
        else if (ph->form == FORM_EMBER) { lr = 1.0f;  lg = 0.58f; lb = 0.25f; }
        float bud_sz = (12.0f + 2.5f * sqrtf((float)bd->count)) * (asleep ? 0.65f : 1.0f);
        float glow_sz = bud_sz * (asleep ? 1.8f : 3.2f) * (1.0f + 0.08f * sinf(time * 4.2f));
        emit_sprite_face(out_faces, &fc, max_faces, sp_glow, vs->tx, vs->ty, glow_sz, glow_sz, 0.0f, lr, lg, lb, asleep ? 0.35f : 0.72f);
        emit_sprite_face(out_faces, &fc, max_faces, sp_petal, vs->tx, vs->ty, bud_sz, bud_sz, atan2f(sdy, sdx) + PI_F * 0.5f, lr * 1.15f, lg * 1.15f, lb * 1.15f, 0.98f);
        (void)form_k;

        // 4. Expressive Face (eyes, cheeks, mouth) with frame-rate-independent smoothing
        float eye_k = 1.0f - expf(-12.0f * dt);
        vs->look += (MU_CLAMP(bd->vx_avg * 0.015f, -5.0f, 5.0f) - vs->look) * eye_k;
        vs->looky += (MU_CLAMP(bd->vy_avg * 0.010f, -3.5f, 3.5f) - vs->looky) * eye_k;
        vs->blink -= dt;
        bool blinking = false;
        if (vs->blink < 0.0f) {
            if (vs->blink > -0.12f) blinking = true;
            else vs->blink = 2.4f + (float)((bd->id * 7u) % 11u) * 0.32f;
        }

        float f_sc = bd->R / 24.0f;
        float face_rot = MU_CLAMP(bd->vx_avg * 0.0007f + ph->tilt * 0.35f, -0.35f, 0.35f);
        float fx_c = bx_c + vs->look * f_sc;
        float fy_c = by_c + (-2.0f + vs->looky) * f_sc;
        float eye_sep = 12.2f * f_sc;
        float eye_sz = 9.2f * f_sc;

        const AtlasSprite *eye_sp = asleep || blinking ? sp_eye_sleep : (bd->hurt_cd > 0.2f || sq_total > 0.32f ? sp_eye_brace : sp_eye_open);
        emit_sprite_face(out_faces, &fc, max_faces, eye_sp, fx_c - eye_sep * cosf(face_rot), fy_c - eye_sep * sinf(face_rot), eye_sz, eye_sz, face_rot, 1, 1, 1, 1);
        emit_sprite_face(out_faces, &fc, max_faces, eye_sp, fx_c + eye_sep * cosf(face_rot), fy_c + eye_sep * sinf(face_rot), eye_sz, eye_sz, face_rot, 1, 1, 1, 1);

        if (!asleep) {
            float ch_sep = 15.5f * f_sc;
            float ch_y = fy_c + 4.5f * f_sc;
            emit_sprite_face(out_faces, &fc, max_faces, sp_cheek, fx_c - ch_sep * cosf(face_rot), ch_y - ch_sep * sinf(face_rot), 8.0f * f_sc, 5.5f * f_sc, face_rot, 1, 1, 1, 0.72f);
            emit_sprite_face(out_faces, &fc, max_faces, sp_cheek, fx_c + ch_sep * cosf(face_rot), ch_y + ch_sep * sinf(face_rot), 8.0f * f_sc, 5.5f * f_sc, face_rot, 1, 1, 1, 0.72f);
            const AtlasSprite *m_sp = (bd->air > 0.08f && bd->vy_avg < -140.0f) ? sp_mouth_o : sp_mouth_sm;
            emit_sprite_face(out_faces, &fc, max_faces, m_sp, fx_c - 3.5f * f_sc * sinf(face_rot), fy_c + 5.0f * f_sc * cosf(face_rot), 8.0f * f_sc, 6.2f * f_sc, face_rot, 1, 1, 1, 0.95f);
        }
    }

    // Compact dead vis states
    for (uint32_t i = 0; i < b->count; ) {
        if (b->states[i].seen_frame != b->frame) b->states[i] = b->states[--b->count];
        else i++;
    }

    *out_vert_count = vc;
    *out_face_count = fc;
}
