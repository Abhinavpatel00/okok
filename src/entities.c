#include "dawn.h"

#include <math.h>
#include <string.h>

#include "mu/mu_macros.h"

void particles_spawn(ParticlePool *pp, float x, float y, float vx, float vy,
                     float sz, float ttl, float r, float g, float b, float a, uint8_t kind) {
    if (pp->count >= MAX_PARTS) return;
    uint32_t i = pp->count++;
    pp->x[i] = x; pp->y[i] = y;
    pp->vx[i] = vx; pp->vy[i] = vy;
    pp->sz[i] = sz;
    pp->life[i] = ttl; pp->ttl[i] = ttl;
    pp->r[i] = r; pp->g[i] = g; pp->b[i] = b; pp->a[i] = a;
    pp->kind[i] = kind;
    pp->ang[i] = (float)(mu_pcg32_next_u32(&pp->rng) % 628u) * 0.01f;
    pp->spin[i] = ((float)(mu_pcg32_next_u32(&pp->rng) % 200u) - 100.0f) * 0.04f;
}

void particles_step_and_draw(ParticlePool *pp, const Assets *as, float dt, float gx, float gy,
                             SpriteRec *out, uint32_t *cnt, uint32_t max_cnt) {
    const AtlasSprite *sp_glow  = assets_find(as, "soft_glow");
    const AtlasSprite *sp_petal = assets_find(as, "spark_petal");
    for (uint32_t i = 0; i < pp->count; ) {
        pp->life[i] -= dt;
        if (pp->life[i] <= 0.0f) {
            uint32_t last = --pp->count;
            if (i != last) {
                pp->x[i] = pp->x[last]; pp->y[i] = pp->y[last];
                pp->vx[i] = pp->vx[last]; pp->vy[i] = pp->vy[last];
                pp->sz[i] = pp->sz[last]; pp->life[i] = pp->life[last]; pp->ttl[i] = pp->ttl[last];
                pp->r[i] = pp->r[last]; pp->g[i] = pp->g[last]; pp->b[i] = pp->b[last]; pp->a[i] = pp->a[last];
                pp->kind[i] = pp->kind[last]; pp->ang[i] = pp->ang[last]; pp->spin[i] = pp->spin[last];
            }
            continue;
        }
        float grav = pp->kind[i] == 2 ? 0.08f : (pp->kind[i] == 1 ? 0.25f : -0.05f);
        pp->vx[i] = (pp->vx[i] + gx * grav * dt) * expf(-1.2f * dt);
        pp->vy[i] = (pp->vy[i] + gy * grav * dt) * expf(-1.2f * dt);
        pp->x[i] += pp->vx[i] * dt;
        pp->y[i] += pp->vy[i] * dt;
        pp->ang[i] += pp->spin[i] * dt;

        if (*cnt < max_cnt) {
            float t01 = 1.0f - pp->life[i] / pp->ttl[i];
            float fade = (1.0f - t01 * t01);
            const AtlasSprite *sp = (pp->kind[i] == 1) ? sp_petal : sp_glow;
            float sz = pp->sz[i] * (pp->kind[i] == 0 ? (1.0f - 0.35f * t01) : 1.0f);
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = { pp->x[i], pp->y[i], sz, sz },
                .anchor_rot = { sp->ax, sp->ay, pp->ang[i], 0.0f },
                .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
                .color      = { pp->r[i], pp->g[i], pp->b[i], pp->a[i] * fade },
                .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
            };
        }
        i++;
    }
}

static void emit_sp(SpriteRec *out, uint32_t *cnt, uint32_t max_cnt, const AtlasSprite *sp,
                    float x, float y, float sc, float rot, float skew,
                    float r, float g, float b, float a, float wake, float flash, float seed) {
    if (*cnt >= max_cnt || !sp) return;
    out[(*cnt)++] = (SpriteRec){
        .pos_size   = { x, y, sp->w * sc, sp->h * sc },
        .anchor_rot = { sp->ax, sp->ay, rot, skew },
        .uv         = { sp->u0, sp->v0, sp->u1, sp->v1 },
        .color      = { r, g, b, a },
        .fx         = { wake, flash, seed, 0.0f },
    };
}

void entities_step(Entities *e, World *w, Physics *ph, ParticlePool *pp,
                   float dt, float time, FormKind *cur_form, float *form_t,
                   bool *out_finished, float *out_shake, float *out_dawn_boost) {
    e->ev_seed = e->ev_glim = e->ev_secret = e->ev_hurt = false;
    if (e->combo < 1) e->combo = 1;
    if (e->combo_t > 0.0f) {
        e->combo_t -= dt;
        if (e->combo_t <= 0.0f) { e->combo = 1; e->combo_t = 0.0f; }
    }

    // 1. Sunseeds (grow Dawnling swarm up to 12 & recharge Lantern Shield!)
    for (uint32_t i = 0; i < e->seed_count; i++) {
        if (e->seeds[i].taken) continue;
        float sx = e->seeds[i].x, sy = e->seeds[i].y;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead || b->bubble) continue;
            if (hypotf(b->cx - sx, b->cy - sy) < b->R + 34.0f) {
                e->seeds[i].taken = true;
                e->got_seeds++;
                e->ev_seed = true;
                e->shield = 1;
                e->combo = MU_MIN(8, e->combo + 1);
                e->combo_t = 3.2f;
                e->score += 100 * e->combo;
                *out_dawn_boost += 0.04f;
                world_stamp_wake(w, sx, sy, 250.0f, 125.0f);
                if (physics_total(ph) < 12) {
                    physics_add(ph, 1, sx, sy - 16.0f, b->vx_avg * 0.4f, -220.0f, 0.7f);
                }
                for (int p = 0; p < 14; p++) {
                    float a = ((float)p / 14.0f) * TAU_F;
                    particles_spawn(pp, sx, sy, cosf(a) * 160.0f, sinf(a) * 160.0f - 40.0f,
                                    16.0f, 0.75f, 1.0f, 0.85f, 0.35f, 0.95f, 1);
                }
                break;
            }
        }
    }

    // 2. Glimmers (magnetic pull, Flow Combo & shield recharge!)
    for (uint32_t i = 0; i < e->glim_count; i++) {
        if (e->glims[i].taken) continue;
        float gx = e->glims[i].x, gy = e->glims[i].y;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead || b->bubble) continue;
            float d = hypotf(b->cx - gx, b->cy - gy);
            if (d < b->R + 72.0f && d > b->R + 40.0f) {
                // Gentle magnetic shimmer toward nearby Dawnling
                e->glims[i].x += (b->cx - gx) * fminf(1.0f, dt * 6.0f);
                e->glims[i].y += (b->cy - gy) * fminf(1.0f, dt * 6.0f);
                gx = e->glims[i].x; gy = e->glims[i].y;
            }
            if (d < b->R + 44.0f) {
                e->glims[i].taken = true;
                e->got_glims++;
                e->ev_glim = true;
                e->combo = MU_MIN(8, e->combo + 1);
                e->combo_t = 2.6f;
                e->score += 15 * e->combo;
                if (e->shield == 0 && ++e->shield_prog >= 5) {
                    e->shield = 1;
                    e->shield_prog = 0;
                }
                world_stamp_wake(w, gx, gy, 130.0f + (float)e->combo * 14.0f, 75.0f);
                for (int p = 0; p < 6; p++) {
                    float a = ((float)p / 6.0f) * TAU_F;
                    particles_spawn(pp, gx, gy, cosf(a) * 110.0f, sinf(a) * 110.0f,
                                    14.0f, 0.45f, 0.45f, 0.95f, 0.92f, 0.9f, 0);
                }
                break;
            }
        }
    }

    // 3. Bouncecaps & Jellies
    for (uint32_t i = 0; i < e->cap_count; i++) {
        Collider *col = &ph->colliders[e->caps[i].col_idx];
        if (e->caps[i].jelly) {
            e->caps[i].y = e->caps[i].y0 + sinf(time * 1.8f + e->caps[i].ph) * e->caps[i].bob;
            col->y = e->caps[i].y;
        }
        if (col->hit) {
            e->caps[i].sq = 0.48f;
            e->caps[i].sq_v = 4.5f;
            e->score += 25 * e->combo;
            e->combo_t = fmaxf(e->combo_t, 2.2f);
        }
        e->caps[i].sq_v += (-260.0f * e->caps[i].sq - 14.0f * e->caps[i].sq_v) * dt;
        e->caps[i].sq = MU_CLAMP(e->caps[i].sq + e->caps[i].sq_v * dt, -0.35f, 0.55f);
    }

    // 4. Prickles (meaningful risk: break combo, scatter 1 Dawnling or shatter Lantern Shield)
    for (uint32_t i = 0; i < e->prickle_count; i++) {
        if (e->prickles[i].hit > 0.0f) e->prickles[i].hit = fmaxf(0.0f, e->prickles[i].hit - dt * 3.0f);
        float px = e->prickles[i].x, py = e->prickles[i].y, pr = e->prickles[i].r;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (b->dead || b->hurt_cd > 0.0f || *cur_form == FORM_STONE) continue;
            float dx = b->cx - px, dy = b->cy - py;
            float d = hypotf(dx, dy);
            if (d < b->R + pr * 0.78f) {
                float nx = dx / fmaxf(d, 1.0f), ny = dy / fmaxf(d, 1.0f);
                for (int k = 0; k < b->n; k++) {
                    b->vx[k] = nx * 420.0f;
                    b->vy[k] = ny * 360.0f - 220.0f;
                }
                b->hurt_cd = 1.25f;
                e->prickles[i].hit = 1.0f;
                e->ev_hurt = true;
                e->combo = 1;
                e->combo_t = 0.0f;
                *out_shake = fmaxf(*out_shake, 0.42f);
                if (b->count > 1) {
                    b->count--;
                    b->R = 24.0f * sqrtf((float)b->count);
                    Body *lost = physics_add(ph, 1, b->cx - nx * 24.0f, b->cy - 20.0f, -nx * 260.0f, -260.0f, 0.85f);
                    if (lost) lost->no_merge = 0.7f;
                } else if (physics_total(ph) <= 1) {
                    if (e->shield > 0) {
                        e->shield = 0;
                        e->shield_prog = 0;
                    } else {
                        e->game_over = true;
                    }
                }
                for (int p = 0; p < 10; p++) {
                    float a = ((float)p / 10.0f) * TAU_F;
                    particles_spawn(pp, b->cx, b->cy, cosf(a) * 180.0f, sinf(a) * 180.0f,
                                    14.0f, 0.45f, 1.0f, 0.55f, 0.65f, 0.9f, 0);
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
                    wp->target = e->shells[i].to;
                    world_stamp_wake(w, e->shells[i].x, e->shells[i].y, 260.0f, 120.0f);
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
            if (!b->dead && hypotf(b->cx - e->blooms[i].x, b->cy - (e->blooms[i].y - 34.0f)) < b->R + 34.0f) {
                *cur_form = e->blooms[i].type;
                *form_t = (*cur_form == FORM_PUFF) ? 7.0f : (*cur_form == FORM_STONE ? 9.0f : 12.0f);
                e->blooms[i].cd = 8.0f;
                world_stamp_wake(w, e->blooms[i].x, e->blooms[i].y, 180.0f, 90.0f);
                break;
            }
        }
    }

    // 7. Sleepy Plugs (require weight >= need)
    for (uint32_t i = 0; i < e->plug_count; i++) {
        Collider *col = &ph->colliders[e->plugs[i].col_idx];
        int load = 0;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && b->cy < e->plugs[i].y && fabsf(b->cx - e->plugs[i].x) < e->plugs[i].r + b->R &&
                (e->plugs[i].y - b->cy) < e->plugs[i].r + b->R + 24.0f) {
                load += b->count;
            }
        }
        e->plugs[i].load = (float)load;
        if (load >= e->plugs[i].need) e->plugs[i].latched = true;
        float target_y = e->plugs[i].latched ? e->plugs[i].y_down : e->plugs[i].y_up;
        e->plugs[i].y += (target_y - e->plugs[i].y) * fminf(1.0f, dt * 1.8f);
        col->y = e->plugs[i].y;
        e->plugs[i].eye += ((e->plugs[i].latched ? 1.0f : 0.0f) - e->plugs[i].eye) * fminf(1.0f, dt * 4.0f);
    }

    // 8. Thin Ice Sheets
    for (uint32_t i = 0; i < e->sheet_count; i++) {
        if (e->sheets[i].broken) continue;
        int weight = 0;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && b->cx >= e->sheets[i].x0 && b->cx <= e->sheets[i].x1 &&
                fabsf(b->cy + b->R - e->sheets[i].y) < 36.0f) {
                weight += (*cur_form == FORM_STONE ? b->count * 4 : b->count);
            }
        }
        if (weight >= e->sheets[i].need) {
            e->sheets[i].crack += dt * 2.2f;
            if (e->sheets[i].crack >= 1.0f) {
                e->sheets[i].broken = true;
                for (uint32_t c = 0; c < e->sheets[i].col_count; c++) {
                    ph->colliders[e->sheets[i].col_start + c].active = false;
                }
                *out_shake = fmaxf(*out_shake, 0.45f);
            }
        }
    }

    // 9. Frozen Sunseeds
    for (uint32_t i = 0; i < e->frozen_count; i++) {
        if (e->frozens[i].broken) continue;
        if (e->frozens[i].hit > 0.0f) e->frozens[i].hit = fmaxf(0.0f, e->frozens[i].hit - dt * 3.0f);
        if (e->frozens[i].cd > 0.0f) e->frozens[i].cd = fmaxf(0.0f, e->frozens[i].cd - dt);
        Collider *col = &ph->colliders[e->frozens[i].col_idx];
        bool melt = (*cur_form == FORM_EMBER);
        if (col->hit && e->frozens[i].cd <= 0.0f) {
            e->frozens[i].hp -= melt ? 2.0f : 1.0f;
            e->frozens[i].hit = 1.0f;
            e->frozens[i].cd = 0.25f;
            *out_shake = fmaxf(*out_shake, 0.3f);
            if (e->frozens[i].hp <= 0.0f) {
                e->frozens[i].broken = true;
                col->active = false;
                e->got_seeds++;
                *out_dawn_boost += 0.04f;
                physics_add(ph, 1, e->frozens[i].x, e->frozens[i].y - 12.0f, 0.0f, -240.0f, 0.7f);
                world_stamp_wake(w, e->frozens[i].x, e->frozens[i].y, 200.0f, 100.0f);
            }
        }
    }

    // 10. Secret Moonblossoms
    for (uint32_t i = 0; i < e->secret_count; i++) {
        if (e->secrets[i].found) {
            e->secrets[i].t = fminf(1.0f, e->secrets[i].t + dt * 2.0f);
            continue;
        }
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && hypotf(b->cx - e->secrets[i].x, b->cy - e->secrets[i].y) < b->R + 36.0f) {
                e->secrets[i].found = true;
                e->got_secrets++;
                *out_dawn_boost += 0.06f;
                world_stamp_wake(w, e->secrets[i].x, e->secrets[i].y, 280.0f, 120.0f);
                break;
            }
        }
    }

    // 11. Great Sunbud Finale
    if (e->has_goal && !e->goal_open) {
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            Body *b = &ph->bodies[bi];
            if (!b->dead && hypotf(b->cx - e->goal_x, b->cy - (e->goal_y - 60.0f)) < b->R + 72.0f) {
                e->goal_open = true;
                *out_finished = true;
                world_stamp_wake(w, e->goal_x, e->goal_y - 60.0f, 900.0f, 220.0f);
                for (int p = 0; p < 36; p++) {
                    float a = ((float)p / 36.0f) * TAU_F;
                    float sp = 140.0f + (float)(p % 5) * 45.0f;
                    particles_spawn(pp, e->goal_x, e->goal_y - 80.0f, cosf(a) * sp, sinf(a) * sp - 120.0f,
                                    20.0f, 1.4f, 1.0f, 0.88f, 0.42f, 0.95f, 1);
                }
                break;
            }
        }
    } else if (e->goal_open) {
        e->goal_t = fminf(1.0f, e->goal_t + dt * 1.4f);
    }

    // 12. Decorative flora sway & Wake pop
    for (uint32_t i = 0; i < e->decor_count; i++) {
        if (!e->decor[i].awake && world_wake_at(w, e->decor[i].x, e->decor[i].y - 10.0f) > 0.5f) {
            e->decor[i].awake = true;
            e->decor[i].wt = 0.0f;
            e->decor_woken++;
        }
        if (e->decor[i].awake) e->decor[i].wt += dt;
        for (uint32_t bi = 0; bi < ph->body_count; bi++) {
            const Body *b = &ph->bodies[bi];
            float dx = e->decor[i].x - b->cx, dy = (e->decor[i].y - 24.0f) - b->cy;
            float rr = b->R + 30.0f;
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

    // Ambient wind / snow particles
    e->wind_acc += dt;
    if (e->wind_acc >= 0.08f) {
        e->wind_acc = 0.0f;
        for (uint32_t wi = 0; wi < ph->wind_count; wi++) {
            const WindStream *ws = &ph->winds[wi];
            if (ws->pt_count < 2) continue;
            uint32_t seg = mu_pcg32_next_u32(&pp->rng) % (ws->pt_count - 1);
            float t = (float)(mu_pcg32_next_u32(&pp->rng) % 100u) * 0.01f;
            float px = ws->pts[seg][0] + (ws->pts[seg + 1][0] - ws->pts[seg][0]) * t;
            float py = ws->pts[seg][1] + (ws->pts[seg + 1][1] - ws->pts[seg][1]) * t;
            float dx = ws->pts[seg + 1][0] - ws->pts[seg][0], dy = ws->pts[seg + 1][1] - ws->pts[seg][1];
            float l = fmaxf(hypotf(dx, dy), 1.0f);
            float off = ((float)(mu_pcg32_next_u32(&pp->rng) % 100u) - 50.0f) * 0.014f * ws->r;
            particles_spawn(pp, px - (dy / l) * off, py + (dx / l) * off,
                            (dx / l) * ws->speed * 0.65f, (dy / l) * ws->speed * 0.65f,
                            ws->bubbles ? 11.0f : 14.0f, 0.65f,
                            ws->bubbles ? 0.7f : 0.95f, 0.96f, 1.0f, 0.55f, ws->bubbles ? 0 : 1);
        }
        if (w->theme.snow) {
            const Body *lead = ph->body_count ? &ph->bodies[0] : NULL;
            if (lead) {
                float sx = lead->cx + ((float)(mu_pcg32_next_u32(&pp->rng) % 1200u) - 600.0f);
                float sy = lead->cy - 420.0f;
                particles_spawn(pp, sx, sy, -35.0f + ph->tilt * 120.0f, 95.0f,
                                9.0f, 4.5f, 0.96f, 0.98f, 1.0f, 0.55f, 2);
            }
        } else {
            const Body *lead = ph->body_count ? &ph->bodies[0] : NULL;
            if (lead && (mu_pcg32_next_u32(&pp->rng) % 3u) == 0u) {
                float fx = lead->cx + ((float)(mu_pcg32_next_u32(&pp->rng) % 1100u) - 550.0f);
                float fy = lead->cy + ((float)(mu_pcg32_next_u32(&pp->rng) % 520u) - 340.0f);
                float vx = ((float)(mu_pcg32_next_u32(&pp->rng) % 60u) - 30.0f);
                float vy = -18.0f - (float)(mu_pcg32_next_u32(&pp->rng) % 24u);
                particles_spawn(pp, fx, fy, vx, vy, 13.0f, 3.2f, 1.0f, 0.92f, 0.62f, 0.45f, 0);
            }
        }
    }
}

void entities_draw_world(const Entities *e, const Physics *ph, const Assets *as,
                         float time, float cam_x, float cam_y, float view_w, float view_h,
                         int layer, SpriteRec *out, uint32_t *cnt, uint32_t max_cnt) {
    float x0 = cam_x - view_w * 0.8f, x1 = cam_x + view_w * 0.8f;
    float y0 = cam_y - view_h * 0.9f, y1 = cam_y + view_h * 0.9f;

    if (layer == 0 || layer == 2) {
        bool want_fg = (layer == 2);
        float depth = want_fg ? 1.28f : 0.55f;
        float parallax_x0 = cam_x * depth - view_w * 0.8f - 640.0f;
        float parallax_x1 = cam_x * depth + view_w * 0.8f + 640.0f;
        float parallax_y0 = cam_y - view_h * 0.9f - 640.0f;
        float parallax_y1 = cam_y + view_h * 0.9f + 640.0f;
        for (uint32_t i = 0; i < e->bg_count; i++) {
            if (e->bg_items[i].fg != want_fg) continue;
            float radius = e->bg_items[i].s * 640.0f;
            if (e->bg_items[i].x + radius < parallax_x0 || e->bg_items[i].x - radius > parallax_x1 ||
                e->bg_items[i].y + radius < parallax_y0 || e->bg_items[i].y - radius > parallax_y1) continue;
            const AtlasSprite *sp = assets_find(as, e->bg_items[i].spr);
            float tr = want_fg ? 0.16f : 0.72f;
            float tg = want_fg ? 0.12f : 0.70f;
            float tb = want_fg ? 0.24f : 0.84f;
            float ta = want_fg ? 0.92f : 0.58f;
            float wf = want_fg ? 2.0f : 0.25f;
            emit_sp(out, cnt, max_cnt, sp, e->bg_items[i].x, e->bg_items[i].y, e->bg_items[i].s,
                    0.0f, 0.0f, tr, tg, tb, ta, wf, 0.0f, (float)i * 0.13f);
        }
        return;
    }

    // Layer 1: Play layer decor, props, and interactive entities
    for (uint32_t i = 0; i < e->decor_count; i++) {
        float x = e->decor[i].x, y = e->decor[i].y;
        if (x < x0 || x > x1 || y < y0 || y > y1) continue;
        const AtlasSprite *sp = assets_find(as, e->decor[i].spr);
        float ang = atan2f(e->decor[i].nx, -e->decor[i].ny);
        float sway = sinf(time * 1.9f + e->decor[i].seed * 19.0f) * 0.07f;
        float pop = e->decor[i].awake ? (1.0f + 0.14f * expf(-e->decor[i].wt * 5.0f) * sinf(e->decor[i].wt * 14.0f)) : 0.92f;
        float sx = e->decor[i].s * pop;
        emit_sp(out, cnt, max_cnt, sp, x, y, sx, ang, sway + e->decor[i].bend,
                1.0f, 1.0f, 1.0f, 1.0f, -1.0f, 0.0f, e->decor[i].seed);
    }

    // Signs & diegetic carved icons
    const AtlasSprite *sp_sign = assets_find(as, "sign_stone");
    for (uint32_t i = 0; i < e->sign_count; i++) {
        float x = e->signs[i].x, y = e->signs[i].y;
        if (x < x0 || x > x1) continue;
        emit_sp(out, cnt, max_cnt, sp_sign, x, y, e->signs[i].s, 0.0f, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f, e->signs[i].seed);
        const char *iname = "icon_tilt";
        if (strcmp(e->signs[i].kind, "jump") == 0) iname = "icon_hop";
        else if (strcmp(e->signs[i].kind, "split") == 0) iname = "icon_split";
        else if (strcmp(e->signs[i].kind, "gather") == 0) iname = "icon_gather";
        const AtlasSprite *sp_ic = assets_find(as, iname);
        emit_sp(out, cnt, max_cnt, sp_ic, x, y - 64.0f * e->signs[i].s, e->signs[i].s, 0.0f, 0.0f, 1, 1, 1, 0.95f, -1.0f, 0.0f, 0.0f);
    }

    // Sleepy Plugs
    const AtlasSprite *sp_plug_s = assets_find(as, "plug_sleep");
    const AtlasSprite *sp_plug_a = assets_find(as, "plug_awake");
    for (uint32_t i = 0; i < e->plug_count; i++) {
        const AtlasSprite *sp = e->plugs[i].latched ? sp_plug_a : sp_plug_s;
        float sc = (e->plugs[i].r * 2.0f) / sp->w;
        emit_sp(out, cnt, max_cnt, sp, e->plugs[i].x, e->plugs[i].y, sc, 0.0f, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f, 0.3f);
    }

    // Bouncecaps & Jellies
    const AtlasSprite *sp_cap = assets_find(as, "bouncecap");
    const AtlasSprite *sp_jel = assets_find(as, "jelly");
    for (uint32_t i = 0; i < e->cap_count; i++) {
        const AtlasSprite *sp = e->caps[i].jelly ? sp_jel : sp_cap;
        float sc = (1.0f - e->caps[i].sq * 0.25f) * (e->caps[i].jelly ? 1.0f : 0.92f);
        emit_sp(out, cnt, max_cnt, sp, e->caps[i].x, e->caps[i].y, sc, e->caps[i].a, 0.0f, 1, 1, 1, 1, -1.0f, 0.0f, 0.2f);
    }

    // Tide Shells
    const AtlasSprite *sp_sh0 = assets_find(as, "tide_shell_closed");
    const AtlasSprite *sp_sh1 = assets_find(as, "tide_shell_open");
    for (uint32_t i = 0; i < e->shell_count; i++) {
        const AtlasSprite *sp = e->shells[i].open ? sp_sh1 : sp_sh0;
        emit_sp(out, cnt, max_cnt, sp, e->shells[i].x, e->shells[i].y, 1.0f, 0.0f, 0.0f, 1, 1, 1, 1, 2.0f, 0.0f, 0.0f);
    }

    // Form Blooms
    for (uint32_t i = 0; i < e->bloom_count; i++) {
        const char *bn = e->blooms[i].type == FORM_PUFF ? "bloom_puff" :
                         (e->blooms[i].type == FORM_STONE ? "bloom_stone" : "bloom_ember");
        const AtlasSprite *sp = assets_find(as, bn);
        float a = e->blooms[i].cd > 0.0f ? 0.32f : 1.0f;
        float sway = sinf(time * 2.2f + e->blooms[i].ph) * 0.06f;
        emit_sp(out, cnt, max_cnt, sp, e->blooms[i].x, e->blooms[i].y, 0.95f, 0.0f, sway, 1, 1, 1, a, 2.0f, 0.0f, 0.0f);
    }

    // Prickles
    const AtlasSprite *sp_pr = assets_find(as, "prickle");
    for (uint32_t i = 0; i < e->prickle_count; i++) {
        float sc = (e->prickles[i].r * 2.2f) / sp_pr->w;
        emit_sp(out, cnt, max_cnt, sp_pr, e->prickles[i].x, e->prickles[i].y, sc,
                sinf(time * 1.4f + e->prickles[i].ph) * 0.12f, 0.0f, 1, 1, 1, 1, -1.0f, e->prickles[i].hit * 0.4f, 0.0f);
    }

    // Frozen Seeds
    const AtlasSprite *sp_fb = assets_find(as, "frozen_block");
    for (uint32_t i = 0; i < e->frozen_count; i++) {
        if (e->frozens[i].broken) continue;
        emit_sp(out, cnt, max_cnt, sp_fb, e->frozens[i].x, e->frozens[i].y, 1.0f, 0.0f, 0.0f, 1, 1, 1, 1, 2.0f, e->frozens[i].hit * 0.5f, 0.0f);
    }

    // Sunseeds & Glimmers (luminous focal anchors!)
    const AtlasSprite *sp_seed = assets_find(as, "sunseed");
    const AtlasSprite *sp_glim = assets_find(as, "glimmer");
    for (uint32_t i = 0; i < e->seed_count; i++) {
        if (e->seeds[i].taken) continue;
        float x = e->seeds[i].x, y = e->seeds[i].y + sinf(time * 2.8f + e->seeds[i].ph) * 5.0f;
        if (x < x0 || x > x1) continue;
        emit_sp(out, cnt, max_cnt, sp_seed, x, y, 0.95f, sinf(time * 2.0f + e->seeds[i].ph) * 0.08f, 0.0f, 1.08f, 1.04f, 0.96f, 1.0f, 2.0f, 0.0f, 0.0f);
    }
    for (uint32_t i = 0; i < e->glim_count; i++) {
        if (e->glims[i].taken) continue;
        float x = e->glims[i].x, y = e->glims[i].y + sinf(time * 3.4f + e->glims[i].ph) * 4.0f;
        if (x < x0 || x > x1) continue;
        emit_sp(out, cnt, max_cnt, sp_glim, x, y, 0.85f, 0.0f, 0.0f, 1.05f, 1.1f, 1.1f, 0.95f, 2.0f, 0.0f, 0.0f);
    }

    // Moonblossoms
    const AtlasSprite *sp_mb = assets_find(as, "moonblossom");
    for (uint32_t i = 0; i < e->secret_count; i++) {
        float sc = e->secrets[i].found ? 1.15f : 0.95f;
        emit_sp(out, cnt, max_cnt, sp_mb, e->secrets[i].x, e->secrets[i].y, sc, 0.0f, 0.0f, 1.05f, 1.05f, 1.1f, 1.0f, 2.0f, 0.0f, 0.0f);
    }

    // Great Sunbud
    if (e->has_goal) {
        const AtlasSprite *sp_bud = assets_find(as, e->goal_open ? "great_bud_open" : "great_bud_closed");
        float sc = e->goal_open ? (1.15f + 0.05f * sinf(time * 3.0f)) : 1.05f;
        emit_sp(out, cnt, max_cnt, sp_bud, e->goal_x, e->goal_y, sc, 0.0f, 0.0f, 1.08f, 1.05f, 1.0f, 1.0f, 2.0f, 0.0f, 0.0f);
    }

    // Paper Reef Fish
    const AtlasSprite *sp_fish = assets_find(as, "fish_a");
    for (uint32_t i = 0; i < e->fish_count; i++) {
        float ang = time * e->fish[i].f + e->fish[i].ph;
        float fx = e->fish[i].x + cosf(ang) * e->fish[i].ax;
        float fy = e->fish[i].y + sinf(ang * 2.0f) * 14.0f;
        float flip = sinf(ang) > 0.0f ? -1.0f : 1.0f;
        if (*cnt < max_cnt) {
            out[(*cnt)++] = (SpriteRec){
                .pos_size   = { fx, fy, sp_fish->w * e->fish[i].s * flip, sp_fish->h * e->fish[i].s },
                .anchor_rot = { sp_fish->ax, sp_fish->ay, 0.0f, 0.0f },
                .uv         = { sp_fish->u0, sp_fish->v0, sp_fish->u1, sp_fish->v1 },
                .color      = { 1, 1, 1, 0.9f },
                .fx         = { 2.0f, 0.0f, 0.0f, 0.0f },
            };
        }
    }
    (void)ph;
}
