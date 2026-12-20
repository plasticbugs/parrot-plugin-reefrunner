// render.c -- see render.h
#include <string.h>
#include "render.h"
#include "font8.h"

const mat_t mats[M_NMAT] = {
    [M_HULL] = {K_WHITE, K_GRAY},       [M_DECK] = {K_LRED, K_MRED},       [M_CANOPY] = {K_CYAN, K_DBLUE},
    [M_FIN] = {K_LRED, K_DRED},         [M_ROCK] = {K_MAGENTA, K_DRED},    [M_ROCKTOP] = {K_LRED, K_MAGENTA},
    [M_SAND] = {K_LYELLOW, K_DYELLOW},  [M_TRUNK] = {K_DYELLOW, K_DRED},   [M_LEAF] = {K_MGREEN, K_DGREEN},
    [M_GOLD] = {K_LYELLOW, K_DYELLOW},  [M_GREEN] = {K_LGREEN, K_MGREEN},  [M_JELLY] = {K_WHITE, K_CYAN},
    [M_CORE] = {K_MAGENTA, K_DRED},     [M_TENT] = {K_LRED, K_MRED},       [M_CRAB] = {K_MRED, K_DRED},
    [M_CLAW] = {K_LRED, K_MRED},        [M_EYE] = {K_LYELLOW, K_DYELLOW},  [M_BOAT] = {K_GRAY, K_BLACK},
    [M_STEEL] = {K_GRAY, K_BLACK},      [M_STRIPE] = {K_DYELLOW, K_BLACK}, [M_HATCH] = {K_DYELLOW, K_DRED},
    [M_TURRET] = {K_MRED, K_DRED},      [M_PICK] = {K_WHITE, K_GRAY},      [M_HOT] = {K_WHITE, K_LYELLOW},
};

render_stats_t render_stats;

void rot_ypr(rot_t *r, uint16_t yaw, uint16_t pitch, uint16_t roll) {
    const int32_t cy = fx3_cos(yaw) >> 1, sy = fx3_sin(yaw) >> 1;      // Q14
    const int32_t cp = fx3_cos(pitch) >> 1, sp = fx3_sin(pitch) >> 1;
    const int32_t cr = fx3_cos(roll) >> 1, sr = fx3_sin(roll) >> 1;
    const int32_t Y[3][3] = {{cy, 0, sy}, {0, FX3_ONE, 0}, {-sy, 0, cy}};
    const int32_t P[3][3] = {{FX3_ONE, 0, 0}, {0, cp, sp}, {0, -sp, cp}};
    const int32_t R[3][3] = {{cr, sr, 0}, {-sr, cr, 0}, {0, 0, FX3_ONE}};
    int32_t t[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            t[i][j] = (P[i][0] * R[0][j] + P[i][1] * R[1][j] + P[i][2] * R[2][j]) >> 14;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r->m[i][j] = (Y[i][0] * t[0][j] + Y[i][1] * t[1][j] + Y[i][2] * t[2][j]) >> 14;
}

// ---- one picture's solids --------------------------------------------------------------
#define MAXP 320
#define MAXF 1400
#define MAXPT 7000
typedef struct { int32_t depth; uint16_t face, n; } dpart_t;
typedef struct { uint16_t pt; uint8_t n, colour; } dface_t;
static dpart_t dparts[MAXP];
static uint16_t order[MAXP];
static dface_t dfaces[MAXF];
static poly_v pts[MAXPT];
static int np, nf, npt;
static poly_canvas cv, hud;
static const fx3_cam *cam;
static int32_t rc, rs;                      // the picture's roll, Q14
static const int32_t LIGHT[3] = {-6086, 13693, -6895};     // towards the sun: up, a little left and behind, Q14

void render_begin(uint8_t *canvas, const fx3_cam *c, uint16_t roll) {
    poly_init(&cv, canvas);
    cv.y1 = VIEW_H;
    poly_init(&hud, canvas);
    hud.y0 = VIEW_H;
    poly_counts_clear(&cv);
    cam = c;
    rc = fx3_cos(roll) >> 1;
    rs = fx3_sin(roll) >> 1;
    np = nf = npt = 0;
}

static void roll_pt(poly_v *s) {                            // turn the picture about its centre
    if (rs == 0) return;
    const int32_t x = s->x - cam->cx, y = s->y - cam->cy;
    s->x = cam->cx + (int32_t)(((int64_t)x * rc - (int64_t)y * rs) >> 14);
    s->y = cam->cy + (int32_t)(((int64_t)x * rs + (int64_t)y * rc) >> 14);
}

static void fill_now(const poly_v *v, int n, uint8_t colour) { poly_fill(&cv, v, n, colour); }

// ---- the sky and the sea -------------------------------------------------------------------
// a point on the horizon: far along this direction
static poly_v horizon_pt(int32_t dx, int32_t dz) {
    fx3_v d = fx3_dir_to_cam(cam, (fx3_v){dx, 0, dz});
    poly_v s;
    fx3_project(cam, d, &s);
    roll_pt(&s);
    return s;
}

// the band between the horizon (moved by `up` pixels toward the sky) and `down` pixels below it
static void horizon_band(int32_t up, int32_t down, uint8_t colour) {
    poly_v a = horizon_pt(-(1 << 20), 1 << 20), b = horizon_pt(1 << 20, 1 << 20);
    int64_t dx = b.x - a.x, dy = b.y - a.y;
    const uint32_t len = fx3_isqrt((uint64_t)(dx * dx + dy * dy));
    if (!len) return;
    const int32_t ux = (int32_t)(dx * 16384 / len), uy = (int32_t)(dy * 16384 / len);   // along, Q14
    const int32_t nx = -uy, ny = ux;                                                     // down the screen
    const int32_t far = 5000 * 16;
    poly_v q[4];
    const int32_t u0 = -up * 16, u1 = down * 16;
    q[0] = (poly_v){a.x - (int32_t)((int64_t)ux * far >> 14) + (int32_t)((int64_t)nx * u0 >> 14),
                    a.y - (int32_t)((int64_t)uy * far >> 14) + (int32_t)((int64_t)ny * u0 >> 14)};
    q[1] = (poly_v){a.x + (int32_t)((int64_t)ux * far >> 14) + (int32_t)((int64_t)nx * u0 >> 14),
                    a.y + (int32_t)((int64_t)uy * far >> 14) + (int32_t)((int64_t)ny * u0 >> 14)};
    q[2] = (poly_v){a.x + (int32_t)((int64_t)ux * far >> 14) + (int32_t)((int64_t)nx * u1 >> 14),
                    a.y + (int32_t)((int64_t)uy * far >> 14) + (int32_t)((int64_t)ny * u1 >> 14)};
    q[3] = (poly_v){a.x - (int32_t)((int64_t)ux * far >> 14) + (int32_t)((int64_t)nx * u1 >> 14),
                    a.y - (int32_t)((int64_t)uy * far >> 14) + (int32_t)((int64_t)ny * u1 >> 14)};
    fill_now(q, 4, colour);
}

// clouds: fixed in the sky (directions), so they move only when the camera turns
static const struct { int16_t yaw, up, w, h; } CLOUDS[] = {
    {-30, 22, 56, 7}, {-9, 30, 40, 5}, {14, 18, 64, 8}, {36, 27, 44, 6},
};

static void patch(int32_t x, int32_t z, int32_t hw, int32_t hd, uint8_t colour) {
    fx3_v w[4] = {{x - hw, 0, z - hd}, {x + hw, 0, z - hd}, {x + hw, 0, z + hd}, {x - hw, 0, z + hd}};
    poly_v s[4];
    for (int i = 0; i < 4; i++) {
        fx3_v p = fx3_to_cam(cam, w[i]);
        if (p.z < 4 * U) return;
        fx3_project(cam, p, &s[i]);
        roll_pt(&s[i]);
    }
    if (s[1].x - s[0].x < 16 && s[0].x - s[1].x < 16) return;      // under a pixel across: left out
    fill_now(s, 4, colour);
}

void render_water(int32_t x, int32_t z, int32_t hw, int32_t hd, uint8_t colour) { patch(x, z, hw, hd, colour); }

void render_background(int32_t cam_z) {
    poly_clear(&cv, K_LBLUE);
    horizon_band(14, 0, K_CYAN);                                    // the haze over the sea
    horizon_band(0, 4000, K_DBLUE);                                 // the sea
    for (unsigned i = 0; i < sizeof CLOUDS / sizeof CLOUDS[0]; i++) {
        const uint16_t yaw = FX3_DEG(CLOUDS[i].yaw);
        fx3_v d = fx3_dir_to_cam(cam, (fx3_v){fx3_sin(yaw) * 64, CLOUDS[i].up * 20000, fx3_cos(yaw) * 64});   // 10-16 degrees up
        if (d.z <= 0) continue;
        poly_v c;
        fx3_project(cam, d, &c);
        const int32_t w = CLOUDS[i].w * 8, h = CLOUDS[i].h * 8;
        poly_v q[6] = {{c.x - w, c.y}, {c.x - w / 2, c.y - h}, {c.x + w / 2, c.y - h}, {c.x + w, c.y},
                       {c.x + w / 2, c.y + h / 2}, {c.x - w / 2, c.y + h / 2}};
        for (int k = 0; k < 6; k++) roll_pt(&q[k]);
        fill_now(q, 6, K_WHITE);
    }
    // whitecaps: dashes fixed on the water every 20 m, so they come at the camera with the speed
    const int32_t step = 20 * U, z0 = (cam_z / step + 1) * step;
    for (int k = 0; k < 7; k++) {
        const int32_t z = z0 + k * step;
        const uint32_t row = (uint32_t)(z / step);
        const int32_t off = (int32_t)((row * 2654435761u) >> 24) * (16 * U) / 256;
        for (int j = -5; j <= 5; j++) patch(j * 16 * U + off - 8 * U, z, 3 * U / 2, U / 4, K_LBLUE);
    }
}

// ---- solids --------------------------------------------------------------------------------
static int face_colour(const mat_t *m, const int32_t nw[3], int flash) {
    if (flash) return K_WHITE;
    const int64_t d = (int64_t)nw[0] * LIGHT[0] + (int64_t)nw[1] * LIGHT[1] + (int64_t)nw[2] * LIGHT[2];
    return d > (int64_t)(16384 * 16384 / 5) ? m->lit : m->shade;
}

void render_model(const model_t *m, fx3_v pos, const rot_t *r, int flash) {
    // the whole model: in front, within the view (with its size), and near enough?
    const fx3_v c = fx3_to_cam(cam, pos);
    const int32_t rad = m->radius * (U / 16);
    if (c.z + rad < cam->near || c.z - rad > 300 * U) { render_stats.culled++; return; }
    const int64_t ax = c.x < 0 ? -c.x : c.x, ay = c.y < 0 ? -c.y : c.y;
    if ((ax - rad) * cam->focal > (int64_t)(c.z + rad) * 150 || (ay - rad) * cam->focal > (int64_t)(c.z + rad) * 130) {
        render_stats.culled++;
        return;
    }
    for (int pi = 0; pi < m->n; pi++) {
        const part_t *p = m->part[pi];
        if (np >= MAXP || nf + p->nf > MAXF || npt + p->nf * 9 > MAXPT) return;
        fx3_v cv3[PART_V];
        int64_t zs = 0;
        for (int i = 0; i < p->nv; i++) {
            const int32_t x = p->v[i][0], y = p->v[i][1], z = p->v[i][2];
            fx3_v w = {pos.x + ((r->m[0][0] * x + r->m[0][1] * y + r->m[0][2] * z) >> 10),
                       pos.y + ((r->m[1][0] * x + r->m[1][1] * y + r->m[1][2] * z) >> 10),
                       pos.z + ((r->m[2][0] * x + r->m[2][1] * y + r->m[2][2] * z) >> 10)};
            cv3[i] = fx3_to_cam(cam, w);
            zs += cv3[i].z;
        }
        dpart_t *d = &dparts[np];
        d->depth = (int32_t)(zs / p->nv);
        d->face = (uint16_t)nf;
        d->n = 0;
        for (int fi = 0; fi < p->nf; fi++) {
            const face_t *f = &p->f[fi];
            int32_t nw[3];                                       // the normal in the world, then the camera's
            for (int k = 0; k < 3; k++) nw[k] = (r->m[k][0] * f->nx + r->m[k][1] * f->ny + r->m[k][2] * f->nz) >> 14;
            int32_t nc[3];
            for (int k = 0; k < 3; k++) nc[k] = (cam->m[k][0] * nw[0] + cam->m[k][1] * nw[1] + cam->m[k][2] * nw[2]) >> 14;
            const fx3_v a = cv3[f->v[0]];
            if ((int64_t)nc[0] * a.x + (int64_t)nc[1] * a.y + (int64_t)nc[2] * a.z >= 0) continue;   // facing away
            fx3_v in[8];
            for (int k = 0; k < f->n; k++) in[k] = cv3[f->v[k]];
            const int n = fx3_face(cam, in, f->n, &pts[npt]);
            if (n < 3) continue;
            for (int k = 0; k < n; k++) roll_pt(&pts[npt + k]);
            dfaces[nf] = (dface_t){(uint16_t)npt, (uint8_t)n, (uint8_t)face_colour(&mats[f->mat], nw, flash)};
            npt += n;
            nf++;
            d->n++;
        }
        if (d->n) { order[np] = (uint16_t)np; np++; render_stats.parts++; }
    }
}

void render_ball(fx3_v pos, int32_t radius, uint8_t colour, int sides, uint16_t turn) {
    const fx3_v c = fx3_to_cam(cam, pos);
    if (c.z < cam->near + radius || c.z > 300 * U || np >= MAXP || nf >= MAXF || npt + sides > MAXPT) return;
    poly_v s;
    fx3_project(cam, c, &s);
    int64_t r = (int64_t)radius * cam->focal * 16 / c.z;
    if (r < 12) r = 12;
    if (r > 4000 * 16) r = 4000 * 16;
    for (int k = 0; k < sides; k++) {
        const uint16_t a = (uint16_t)(turn + k * 65536 / sides);
        pts[npt + k] = (poly_v){s.x + (int32_t)((r * fx3_cos(a)) >> 15), s.y + (int32_t)((r * fx3_sin(a)) >> 15)};
        roll_pt(&pts[npt + k]);
    }
    dparts[np] = (dpart_t){c.z, (uint16_t)nf, 1};
    dfaces[nf++] = (dface_t){(uint16_t)npt, (uint8_t)sides, colour};
    npt += sides;
    order[np] = (uint16_t)np;
    np++;
}

void render_flush(void) {
    for (int i = 1; i < np; i++) {                              // far first: insertion, the order is nearly kept
        const uint16_t o = order[i];
        int j = i;
        while (j > 0 && dparts[order[j - 1]].depth < dparts[o].depth) { order[j] = order[j - 1]; j--; }
        order[j] = o;
    }
    for (int i = 0; i < np; i++) {
        const dpart_t *d = &dparts[order[i]];
        for (int k = 0; k < d->n; k++) {
            const dface_t *f = &dfaces[d->face + k];
            fill_now(&pts[f->pt], f->n, f->colour);
            render_stats.faces++;
        }
    }
    np = nf = npt = 0;
}

void render_cross(fx3_v at, uint8_t colour) {
    const fx3_v c = fx3_to_cam(cam, at);
    if (c.z < 8 * U) return;
    poly_v s;
    fx3_project(cam, c, &s);
    roll_pt(&s);
    const int x = s.x / 16, y = s.y / 16;
    poly_rect(&cv, x - 4, y, 3, 1, colour);
    poly_rect(&cv, x + 2, y, 3, 1, colour);
    poly_rect(&cv, x, y - 4, 1, 3, colour);
    poly_rect(&cv, x, y + 2, 1, 3, colour);
}

// ---- the HUD and text ------------------------------------------------------------------------
void render_rect(int x, int y, int w, int h, uint8_t colour) {
    poly_canvas c = cv;
    c.y0 = 0;
    c.y1 = POLY_H;
    poly_rect(&c, x, y, w, h, colour);
}

void render_text(int x, int y, const char *s, uint8_t colour) {
    for (; *s; s++, x += 8) {
        int ch = *s >= 'a' && *s <= 'z' ? *s - 32 : *s;
        if (ch < 32 || ch > 95) ch = '?';
        const uint8_t *g = font8[ch - 32];
        for (int r = 0; r < 8; r++)
            for (int b = 0; b < 8; b++)
                if (g[r] & (0x80 >> b) && x + b >= 0 && x + b < POLY_W && y + r >= 0 && y + r < POLY_H)
                    cv.pix[(y + r) * POLY_W + x + b] = colour;
    }
}

void render_box_text(int row, const char *s, uint8_t fg, uint8_t bg) {
    const int n = (int)strlen(s), cells = n + 2;
    const int x0 = (32 - cells) / 2 * 8;
    render_rect(x0, row * 8 - 4, cells * 8, 16, bg);
    render_text(x0 + 8, row * 8, s, fg);
}
