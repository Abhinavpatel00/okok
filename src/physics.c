#include "dawn.h"

#include <math.h>
#include <string.h>

#include "mu/mu_macros.h"

#define PH_G          1460.0f
#define PH_R1         24.0f
#define PH_RP         3.0f
#define PH_K_SHAPE    0.068f
#define PH_K_EDGE     0.62f
#define PH_K_AREA     0.94f
#define PH_AIR_DRAG   0.09f
#define PH_MAX_SPD    1360.0f
#define PH_JUMP_MIN   460.0f
#define PH_JUMP_MAX   810.0f
#define PH_ITERS      4
#define PH_MAX_TILT   0.46f
#define PH_ASSIST     1.85f

void physics_init(Physics *ph, World *w) {
    memset(ph, 0, sizeof *ph);
    ph->world = w;
    ph->next_id = 1;
}

Body *physics_add(Physics *ph, int count, float x, float y, float vx, float vy, float scale) {
    if (ph->body_count >= MAX_BODIES) return NULL;
    Body *b = &ph->bodies[ph->body_count++];
    memset(b, 0, sizeof *b);
    b->id = ph->next_id++;
    b->count = count;
    b->R = PH_R1 * sqrtf((float)count);
    int n = (int)roundf(11.0f + 4.2f * sqrtf((float)count));
    b->n = MU_CLAMP(n, 14, 30);
    b->s = scale;
    for (int i = 0; i < b->n; i++) {
        float a = ((float)i / (float)b->n) * TAU_F;
        float ca = cosf(a), sa = sinf(a);
        b->rx[i] = ca * b->R;
        b->ry[i] = sa * b->R;
        b->rm[i] = 0.95f / powf(powf(fabsf(ca), 3.2f) + powf(fabsf(sa), 3.2f), 1.0f / 3.2f);
        b->px[i] = b->ox[i] = x + b->rx[i] * scale;
        b->py[i] = b->oy[i] = y + b->ry[i] * scale;
        b->vx[i] = vx;
        b->vy[i] = vy;
    }
    b->L0 = 2.0f * b->R * sinf(PI_F / (float)b->n);
    b->A0 = 0.5f * (float)b->n * b->R * b->R * sinf(TAU_F / (float)b->n);
    b->cx = b->pcx = x;
    b->cy = b->pcy = y;
    b->vx_avg = vx;
    b->vy_avg = vy;
    b->cnx = 0.0f;
    b->cny = -1.0f;
    return b;
}

Body *physics_leader(Physics *ph) {
    Body *best = NULL;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (!b->dead && !b->bubble && (!best || b->count > best->count)) best = b;
    }
    return best ? best : (ph->body_count ? &ph->bodies[0] : NULL);
}

int physics_total(const Physics *ph) {
    int t = 0;
    for (uint32_t i = 0; i < ph->body_count; i++) {
        if (!ph->bodies[i].dead) t += ph->bodies[i].count;
    }
    return t;
}

bool physics_jump(Physics *ph, float power, float mult) {
    bool did = false;
    float p = power * mult;
    float imp_base = (PH_JUMP_MIN + (PH_JUMP_MAX - PH_JUMP_MIN) * p) *
                     (ph->form == FORM_PUFF ? 1.18f : (ph->form == FORM_STONE ? 0.85f : 1.0f));
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        if (b->dead || b->bubble) continue;
        bool can_ground = b->air < 0.14f;
        bool can_swim   = b->wet > 0.30f && b->swim_cd <= 0.0f;
        if (!can_ground && !can_swim) continue;
        float jx = can_ground ? (b->cnx * 0.25f) : (sinf(ph->tilt) * 0.35f);
        float jy = -1.0f;
        float jl = hypotf(jx, jy);
        jx /= jl; jy /= jl;
        float imp = can_swim ? (imp_base * 0.65f) : imp_base;
        for (int k = 0; k < b->n; k++) {
            b->vx[k] += jx * imp;
            b->vy[k] += jy * imp;
        }
        b->air = 0.2f;
        b->ground_t = 0.0f;
        if (can_swim) b->swim_cd = 0.26f;
        b->sq = -0.35f;
        b->sq_v = -4.2f;
        did = true;
    }
    if (did) ph->ev_jumped = true;
    return did;
}

void physics_split_all(Physics *ph) {
    uint32_t orig_n = ph->body_count;
    bool did = false;
    for (uint32_t bi = 0; bi < orig_n; bi++) {
        Body *b = &ph->bodies[bi];
        if (b->dead || b->bubble || b->count <= 1) continue;
        int n = b->count;
        float cx = b->cx, cy = b->cy, vx = b->vx_avg, vy = b->vy_avg;
        b->dead = true;
        for (int k = 0; k < n && ph->body_count < MAX_BODIES; k++) {
            float a = ((float)k / (float)n) * TAU_F - PI_F * 0.5f;
            float ox = cosf(a) * b->R * 0.55f;
            float oy = sinf(a) * b->R * 0.55f;
            Body *nb = physics_add(ph, 1, cx + ox, cy + oy, vx + cosf(a) * 190.0f, vy + sinf(a) * 140.0f - 120.0f, 0.85f);
            if (nb) nb->no_merge = 0.45f;
        }
        did = true;
    }
    // Compact dead bodies
    for (uint32_t i = 0; i < ph->body_count; ) {
        if (ph->bodies[i].dead) ph->bodies[i] = ph->bodies[--ph->body_count];
        else i++;
    }
    if (did) ph->ev_split = true;
}

void physics_step(Physics *ph, float dt) {
    ph->time += dt;
    float gx = PH_G * sinf(ph->tilt);
    float gy = PH_G * cosf(ph->tilt);

    for (uint32_t i = 0; i < ph->collider_count; i++) {
        ph->colliders[i].hit = false;
    }

    // Gather pull
    if (ph->gather && ph->body_count > 1) {
        for (uint32_t i = 0; i < ph->body_count; i++) {
            Body *b = &ph->bodies[i];
            if (b->dead || b->bubble) continue;
            Body *best = NULL;
            float bd = 560.0f;
            for (uint32_t j = 0; j < ph->body_count; j++) {
                if (i == j) continue;
                Body *o = &ph->bodies[j];
                if (o->dead || o->bubble) continue;
                float d = hypotf(o->cx - b->cx, o->cy - b->cy) - o->R - b->R;
                if (d < bd) { bd = d; best = o; }
            }
            if (best) {
                float dx = best->cx - b->cx, dy = best->cy - b->cy;
                float l = fmaxf(hypotf(dx, dy), 1.0f);
                float w = (float)best->count / (float)(best->count + b->count);
                b->ax += (dx / l) * 1550.0f * w;
                b->ay += (dy / l) * 1550.0f * w;
            }
        }
    }

    // Winds / currents
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *b = &ph->bodies[i];
        b->in_wind = fmaxf(0.0f, b->in_wind - dt * 3.0f);
        if (b->dead || b->bubble || (ph->form == FORM_STONE && ph->morph > 0.5f)) continue;
        for (uint32_t wi = 0; wi < ph->wind_count; wi++) {
            const WindStream *ws = &ph->winds[wi];
            if (!ws->carry_all && b->count > 1) continue;
            float best_d = ws->r, tx = 0.0f, ty = 0.0f;
            for (uint32_t s = 0; s + 1 < ws->pt_count; s++) {
                float ax = ws->pts[s][0], ay = ws->pts[s][1];
                float ex = ws->pts[s + 1][0] - ax, ey = ws->pts[s + 1][1] - ay;
                float l2 = ex * ex + ey * ey;
                float t = l2 > 1e-6f ? MU_CLAMP(((b->cx - ax) * ex + (b->cy - ay) * ey) / l2, 0.0f, 1.0f) : 0.0f;
                float dx = b->cx - (ax + ex * t), dy = b->cy - (ay + ey * t);
                float d = hypotf(dx, dy);
                if (d < best_d) {
                    best_d = d;
                    float l = fmaxf(hypotf(ex, ey), 1.0f);
                    tx = ex / l; ty = ey / l;
                }
            }
            if (best_d < ws->r) {
                float str = (1.0f - best_d / ws->r);
                b->in_wind = fmaxf(b->in_wind, str);
                b->ax += tx * ws->speed * 3.6f * str;
                b->ay += ty * ws->speed * 3.6f * str - 650.0f * str;
            }
        }
    }

    // Integrate each body
    for (uint32_t bi = 0; bi < ph->body_count; bi++) {
        Body *b = &ph->bodies[bi];
        if (b->dead) continue;
        b->age += dt;
        if (b->no_merge > 0.0f) b->no_merge = fmaxf(0.0f, b->no_merge - dt);
        if (b->bounce_cd > 0.0f) b->bounce_cd = fmaxf(0.0f, b->bounce_cd - dt);
        if (b->swim_cd > 0.0f) b->swim_cd = fmaxf(0.0f, b->swim_cd - dt);
        if (b->hurt_cd > 0.0f) b->hurt_cd = fmaxf(0.0f, b->hurt_cd - dt);
        b->s += (1.0f - b->s) * fminf(1.0f, dt * 11.0f);

        float grav_scale = (ph->form == FORM_PUFF) ? 0.42f : (ph->form == FORM_STONE ? 1.55f : 1.0f);
        float bx_acc = gx * grav_scale + b->ax;
        float by_acc = gy * grav_scale + b->ay;
        b->ax = b->ay = 0.0f;

        if (b->air < 0.08f) {
            // Smooth slope-hugging roll drive along ground tangent
            float tx = -b->cny, ty = b->cnx;
            float align = tx * sinf(ph->tilt);
            bx_acc += tx * align * PH_G * (PH_ASSIST - 0.8f);
            by_acc += ty * align * PH_G * 0.25f;
        } else {
            // Responsive midair glide control
            bx_acc += gx * 0.35f;
        }

        // Water buoyancy
        b->wet = 0.0f;
        for (uint32_t wi = 0; wi < ph->water_count; wi++) {
            const WaterPool *wp = &ph->waters[wi];
            if (b->cx < wp->x0 || b->cx > wp->x1 || b->cy > wp->y1) continue;
            float sub = MU_CLAMP((b->cy + b->R - wp->y) / (2.0f * b->R), 0.0f, 1.0f);
            if (sub > b->wet) b->wet = sub;
        }
        if (b->wet > 0.0f) {
            // Single dawnlings float; heavy merged dawnlings sink to walk sea floor
            float buoy = (b->count == 1 && ph->form != FORM_STONE) ? 1.48f : 0.42f;
            by_acc -= PH_G * buoy * b->wet;
        }

        int n = b->n;
        float drag = expf(-(PH_AIR_DRAG + b->wet * 2.6f) * dt);
        for (int i = 0; i < n; i++) {
            b->ox[i] = b->px[i];
            b->oy[i] = b->py[i];
            b->vx[i] = (b->vx[i] + bx_acc * dt) * drag;
            b->vy[i] = (b->vy[i] + by_acc * dt) * drag;
            float sp = hypotf(b->vx[i], b->vy[i]);
            if (sp > PH_MAX_SPD) {
                float sc = PH_MAX_SPD / sp;
                b->vx[i] *= sc; b->vy[i] *= sc;
            }
            b->px[i] += b->vx[i] * dt;
            b->py[i] += b->vy[i] * dt;
        }

        // Compute centroid
        float cx = 0.0f, cy = 0.0f;
        for (int i = 0; i < n; i++) { cx += b->px[i]; cy += b->py[i]; }
        cx /= (float)n; cy /= (float)n;

        // Solve constraints
        float k_stone = (ph->form == FORM_STONE) ? ph->morph : 0.0f;
        for (int it = 0; it < PH_ITERS; it++) {
            // 1. Edge length constraints
            float L0 = b->L0 * b->s;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                float dx = b->px[j] - b->px[i], dy = b->py[j] - b->py[i];
                float d = fmaxf(hypotf(dx, dy), 1e-4f);
                float diff = (d - L0) / d * 0.5f * PH_K_EDGE;
                b->px[i] += dx * diff; b->py[i] += dy * diff;
                b->px[j] -= dx * diff; b->py[j] -= dy * diff;
            }

            // 2. Area preservation
            float area = 0.0f;
            for (int i = 0; i < n; i++) {
                int j = (i + 1) % n;
                area += b->px[i] * b->py[j] - b->px[j] * b->py[i];
            }
            area *= 0.5f;
            float target_area = b->A0 * b->s * b->s * (1.0f - b->squash * 0.12f);
            float perim = L0 * (float)n;
            float da = (target_area - area) / fmaxf(perim, 1.0f) * PH_K_AREA;
            for (int i = 0; i < n; i++) {
                int ip = (i - 1 + n) % n, in = (i + 1) % n;
                float tx = b->px[in] - b->px[ip], ty = b->py[in] - b->py[ip];
                float tl = fmaxf(hypotf(tx, ty), 1.0f);
                b->px[i] += (ty / tl) * da;
                b->py[i] -= (tx / tl) * da;
            }

            // 3. Rest shape pull (rotates with body angle, squashes on charge)
            cx = 0.0f; cy = 0.0f;
            for (int i = 0; i < n; i++) { cx += b->px[i]; cy += b->py[i]; }
            cx /= (float)n; cy /= (float)n;
            float ca = cosf(b->angle), sa = sinf(b->angle);
            float sx_s = b->s * (1.0f + b->squash * 0.34f);
            float sy_s = b->s * (1.0f - b->squash * 0.28f);
            for (int i = 0; i < n; i++) {
                float rmult = 1.0f + (b->rm[i] - 1.0f) * k_stone;
                float lx = b->rx[i] * rmult * sx_s;
                float ly = b->ry[i] * rmult * sy_s;
                float tx = cx + (ca * lx - sa * ly);
                float ty = cy + (sa * lx + ca * ly);
                b->px[i] += (tx - b->px[i]) * PH_K_SHAPE;
                b->py[i] += (ty - b->py[i]) * PH_K_SHAPE;
            }
        }

        // 4. World SDF & Collider collisions + Smooth Exponential Tangential Drag (no stick-slip chatter)
        bool on_ice = false;
        for (uint32_t si = 0; si < ph->slick_count; si++) {
            const SlickZone *sz = &ph->slicks[si];
            if (b->cx >= sz->x0 && b->cx <= sz->x1 && b->cy >= sz->y0 && b->cy <= sz->y1) {
                on_ice = true; break;
            }
        }
        float tang_keep = expf(-(on_ice ? 0.35f : 5.2f) * dt);

        b->contacts = 0;
        b->impact = 0.0f;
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
                    if (-vn > b->impact) b->impact = -vn;
                    float rest = (ph->form == FORM_STONE) ? 0.06f : 0.14f;
                    b->vx[i] -= (1.0f + rest) * vn * nx;
                    b->vy[i] -= (1.0f + rest) * vn * ny;
                }
                // Smooth viscous rolling drag instead of discontinuous static friction lock
                float tx = -ny, ty = nx;
                float vt = b->vx[i] * tx + b->vy[i] * ty;
                float nvt = vt * tang_keep;
                b->vx[i] += (nvt - vt) * tx;
                b->vy[i] += (nvt - vt) * ty;
                b->contacts++;
                sum_nx += nx; sum_ny += ny;
            }
            for (uint32_t ci = 0; ci < ph->collider_count; ci++) {
                Collider *c = &ph->colliders[ci];
                if (!c->active) continue;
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
                        float bx_d = c->nx != 0.0f || c->ny != 0.0f ? c->nx : nx;
                        float by_d = c->nx != 0.0f || c->ny != 0.0f ? c->ny : ny;
                        for (int k = 0; k < n; k++) {
                            b->vx[k] = bx_d * c->bounce + b->vx[k] * 0.35f;
                            b->vy[k] = by_d * c->bounce;
                        }
                        b->bounce_cd = 0.18f;
                        b->sq = -0.45f;
                        b->sq_v = -5.0f;
                    } else {
                        float vn = b->vx[i] * nx + b->vy[i] * ny;
                        if (vn < 0.0f) {
                            b->vx[i] -= 1.1f * vn * nx;
                            b->vy[i] -= 1.1f * vn * ny;
                        }
                    }
                    b->contacts++;
                    sum_nx += nx; sum_ny += ny;
                }
            }
        }

        // Update centroid, velocities, ground state, and springy landing squash
        b->pcx = b->cx; b->pcy = b->cy;
        cx = 0.0f; cy = 0.0f;
        float vx_s = 0.0f, vy_s = 0.0f;
        for (int i = 0; i < n; i++) {
            cx += b->px[i]; cy += b->py[i];
            vx_s += b->vx[i]; vy_s += b->vy[i];
        }
        b->cx = cx / (float)n; b->cy = cy / (float)n;
        b->vx_avg = vx_s / (float)n; b->vy_avg = vy_s / (float)n;
        b->angle += (b->vx_avg / fmaxf(b->R, 12.0f)) * dt;

        if (b->contacts > 0) {
            float nl = fmaxf(hypotf(sum_nx, sum_ny), 1e-4f);
            b->cnx += (sum_nx / nl - b->cnx) * fminf(1.0f, dt * 20.0f);
            b->cny += (sum_ny / nl - b->cny) * fminf(1.0f, dt * 20.0f);
            if (b->air > 0.12f && b->impact > 220.0f) {
                float imp01 = MU_CLAMP((b->impact - 220.0f) / 650.0f, 0.0f, 1.0f);
                b->sq = fmaxf(b->sq, imp01 * 0.42f);
                b->sq_v += imp01 * 6.5f;
                ph->ev_landed = true;
                ph->ev_land_speed = fmaxf(ph->ev_land_speed, b->impact);
            }
            b->air = 0.0f;
            b->ground_t += dt;
        } else {
            b->air += dt;
            b->ground_t = 0.0f;
        }

        // Damped spring for landing squash/stretch
        float sq_acc = -240.0f * b->sq - 14.0f * b->sq_v;
        b->sq_v += sq_acc * dt;
        b->sq = MU_CLAMP(b->sq + b->sq_v * dt, -0.5f, 0.55f);
        b->gnd += ((b->contacts > 0 ? 1.0f : 0.0f) - b->gnd) * fminf(1.0f, dt * 14.0f);
    }

    // Body-to-body soft separation & merging
    for (uint32_t i = 0; i < ph->body_count; i++) {
        Body *a = &ph->bodies[i];
        if (a->dead || a->bubble) continue;
        for (uint32_t j = i + 1; j < ph->body_count; j++) {
            Body *b = &ph->bodies[j];
            if (b->dead || b->bubble) continue;
            float dx = b->cx - a->cx, dy = b->cy - a->cy;
            float rr = a->R + b->R;
            float d2 = dx * dx + dy * dy;
            if (d2 < rr * rr * 0.96f) {
                if ((ph->gather || (a->no_merge <= 0.0f && b->no_merge <= 0.0f && d2 < rr * rr * 0.52f))) {
                    // Merge into larger body
                    int total = a->count + b->count;
                    float wa = (float)a->count / (float)total, wb = (float)b->count / (float)total;
                    float nx = a->cx * wa + b->cx * wb;
                    float ny = a->cy * wa + b->cy * wb;
                    float nvx = a->vx_avg * wa + b->vx_avg * wb;
                    float nvy = a->vy_avg * wa + b->vy_avg * wb;
                    a->dead = true;
                    b->dead = true;
                    physics_add(ph, total, nx, ny, nvx, nvy, 1.08f);
                    ph->ev_merged = true;
                    break;
                } else {
                    float d = fmaxf(hypotf(dx, dy), 1.0f);
                    float push = (rr - d) * 0.35f;
                    float px = (dx / d) * push, py = (dy / d) * push;
                    for (int k = 0; k < a->n; k++) { a->px[k] -= px; a->py[k] -= py; }
                    for (int k = 0; k < b->n; k++) { b->px[k] += px; b->py[k] += py; }
                }
            }
        }
    }

    // Compact dead bodies
    for (uint32_t i = 0; i < ph->body_count; ) {
        if (ph->bodies[i].dead) ph->bodies[i] = ph->bodies[--ph->body_count];
        else i++;
    }
}
