// models.c -- the solids, built once at the start. Each part is convex, so
// dropping the faces turned away from the camera draws it right; a model's
// parts are sorted with everything else. Faces get their outward normals here.
#include <string.h>
#include "models.h"

model_t models[MD_N];
static part_t pool[64];
static int npool;

// the faces of a part, their corners set: point each normal out (from the part's middle)
static void orient(part_t *p) {
    int32_t c[3] = {0, 0, 0};
    for (int i = 0; i < p->nv; i++)
        for (int k = 0; k < 3; k++) c[k] += p->v[i][k];
    for (int k = 0; k < 3; k++) c[k] /= p->nv;
    for (int fi = 0; fi < p->nf; fi++) {
        face_t *f = &p->f[fi];
        const int16_t *a = p->v[f->v[0]], *b = p->v[f->v[1]], *d = p->v[f->v[2]];
        int64_t e1[3], e2[3], n[3];
        for (int k = 0; k < 3; k++) { e1[k] = b[k] - a[k]; e2[k] = d[k] - a[k]; }
        n[0] = e1[1] * e2[2] - e1[2] * e2[1];
        n[1] = e1[2] * e2[0] - e1[0] * e2[2];
        n[2] = e1[0] * e2[1] - e1[1] * e2[0];
        int64_t fc[3] = {0, 0, 0};
        for (int i = 0; i < f->n; i++)
            for (int k = 0; k < 3; k++) fc[k] += p->v[f->v[i]][k];
        int64_t out = 0;
        for (int k = 0; k < 3; k++) out += n[k] * (fc[k] / f->n - c[k]);
        if (out < 0) {
            for (int k = 0; k < 3; k++) n[k] = -n[k];
            for (int i = 0; i < f->n / 2; i++) { uint8_t t = f->v[i]; f->v[i] = f->v[f->n - 1 - i]; f->v[f->n - 1 - i] = t; }
        }
        const uint32_t len = fx3_isqrt((uint64_t)(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
        if (!len) { f->nx = 0; f->ny = 16384; f->nz = 0; continue; }
        f->nx = (int16_t)(n[0] * 16384 / len);
        f->ny = (int16_t)(n[1] * 16384 / len);
        f->nz = (int16_t)(n[2] * 16384 / len);
    }
}

static part_t *part_new(void) { part_t *p = &pool[npool++]; memset(p, 0, sizeof *p); return p; }
static void quad(part_t *p, int a, int b, int c, int d, int mat) {
    p->f[p->nf++] = (face_t){4, (uint8_t)mat, {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d}, 0, 0, 0};
}
static void vert(part_t *p, int x, int y, int z) {
    p->v[p->nv][0] = (int16_t)x; p->v[p->nv][1] = (int16_t)y; p->v[p->nv][2] = (int16_t)z; p->nv++;
}

// a box from (x0,y0,z0) to (x1,y1,z1), its front (z1) face shrunk to taper/256 about its middle
static part_t *box(int x0, int y0, int z0, int x1, int y1, int z1, int taper, int mat, int mat_top) {
    part_t *p = part_new();
    const int cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
    const int fx0 = cx + (x0 - cx) * taper / 256, fx1 = cx + (x1 - cx) * taper / 256;
    const int fy0 = cy + (y0 - cy) * taper / 256, fy1 = cy + (y1 - cy) * taper / 256;
    vert(p, x0, y0, z0); vert(p, x1, y0, z0); vert(p, x1, y1, z0); vert(p, x0, y1, z0);
    vert(p, fx0, fy0, z1); vert(p, fx1, fy0, z1); vert(p, fx1, fy1, z1); vert(p, fx0, fy1, z1);
    quad(p, 0, 1, 2, 3, mat);           // back
    quad(p, 4, 5, 6, 7, mat);           // front
    quad(p, 0, 1, 5, 4, mat);           // bottom
    quad(p, 3, 2, 6, 7, mat_top);       // top
    quad(p, 0, 3, 7, 4, mat);           // left
    quad(p, 1, 2, 6, 5, mat);           // right
    orient(p);
    return p;
}

// an upright prism of `sides` (at most 8), radii rx and rz, from y0 to y1, its top scaled by top/256
static part_t *prism(int sides, int cx, int cz, int rx, int rz, int y0, int y1, int top, int phase, int mat, int mat_top) {
    part_t *p = part_new();
    for (int i = 0; i < sides; i++) {
        const uint16_t a = (uint16_t)(phase + i * 65536 / sides);
        const int x = rx * fx3_sin(a) / 32768, z = rz * fx3_cos(a) / 32768;
        vert(p, cx + x, y0, cz + z);
        vert(p, cx + x * top / 256, y1, cz + z * top / 256);
    }
    for (int i = 0; i < sides; i++) {
        const int j = (i + 1) % sides;
        quad(p, 2 * i, 2 * j, 2 * j + 1, 2 * i + 1, mat);
    }
    face_t t = {(uint8_t)sides, (uint8_t)mat_top, {0}, 0, 0, 0}, b = {(uint8_t)sides, (uint8_t)mat, {0}, 0, 0, 0};
    for (int i = 0; i < sides; i++) { t.v[i] = (uint8_t)(2 * i + 1); b.v[i] = (uint8_t)(2 * i); }
    p->f[p->nf++] = t;
    p->f[p->nf++] = b;
    orient(p);
    return p;
}

// a diamond: four corners round the middle at radius r, a top at +ry and a bottom at -ry2
static part_t *diamond(int cx, int cy, int cz, int r, int ry, int ry2, int mat_top, int mat_bot) {
    part_t *p = part_new();
    vert(p, cx - r, cy, cz); vert(p, cx, cy, cz + r); vert(p, cx + r, cy, cz); vert(p, cx, cy, cz - r);
    vert(p, cx, cy + ry, cz); vert(p, cx, cy - ry2, cz);
    for (int i = 0; i < 4; i++) {
        const int j = (i + 1) % 4;
        p->f[p->nf++] = (face_t){3, (uint8_t)mat_top, {(uint8_t)i, (uint8_t)j, 4}, 0, 0, 0};
        p->f[p->nf++] = (face_t){3, (uint8_t)mat_bot, {(uint8_t)i, (uint8_t)j, 5}, 0, 0, 0};
    }
    orient(p);
    return p;
}

static void model(int id, int radius, int n, ...);
#include <stdarg.h>
static void model(int id, int radius, int n, ...) {
    va_list ap;
    va_start(ap, n);
    models[id].n = (uint8_t)n;
    models[id].radius = (int16_t)radius;
    for (int i = 0; i < n; i++) models[id].part[i] = va_arg(ap, part_t *);
    va_end(ap);
}

static part_t *palm(int x, int z, int lean) {
    (void)lean;
    return box(x - 3, 20, z - 3, x + 3, 118, z + 3, 200, M_TRUNK, M_TRUNK);
}

void models_init(void) {
    npool = 0;
    // the hover-skiff: two pontoons, a deck between them, a bubble canopy, a tail fin and a spoiler
    model(MD_SKIFF, 56, 6,
          box(-27, -6, -34, -15, 4, 30, 120, M_HULL, M_HULL),
          box(15, -6, -34, 27, 4, 30, 120, M_HULL, M_HULL),
          box(-15, -1, -24, 15, 5, 18, 190, M_DECK, M_DECK),
          box(-7, 5, -10, 7, 13, 10, 110, M_CANOPY, M_CANOPY),
          box(-2, 5, -32, 2, 20, -20, 150, M_FIN, M_FIN),
          box(-24, 14, -33, 24, 16, -27, 256, M_FIN, M_FIN));
    // a jelly drone: a bell, a glowing underside and three trailing strands
    model(MD_JELLY, 44, 5,
          diamond(0, 0, 0, 22, 18, 4, M_JELLY, M_CORE),
          diamond(0, -6, 0, 10, 2, 10, M_CORE, M_CORE),
          box(-10, -34, -2, -7, -10, 2, 256, M_TENT, M_TENT),
          box(-1, -38, -2, 2, -10, 2, 256, M_TENT, M_TENT),
          box(7, -34, -2, 10, -10, 2, 256, M_TENT, M_TENT));
    // a crab tank: a low shell, two claws ahead, two eyes on stalks
    model(MD_CRAB, 44, 5,
          box(-20, 0, -14, 20, 12, 14, 220, M_CRAB, M_CRAB),
          box(-24, 2, 12, -11, 10, 28, 140, M_CLAW, M_CLAW),
          box(11, 2, 12, 24, 10, 28, 140, M_CLAW, M_CLAW),
          box(-9, 12, 4, -4, 21, 9, 256, M_EYE, M_EYE),
          box(4, 12, 4, 9, 21, 9, 256, M_EYE, M_EYE));
    // a skimmer boat: a long pointed hull and a cabin
    model(MD_BOAT, 56, 2,
          box(-14, 0, -36, 14, 9, 36, 60, M_BOAT, M_BOAT),
          box(-8, 9, -14, 8, 17, 6, 200, M_STEEL, M_STEEL));
    // reef rocks: six-sided stacks narrowing to the top
    model(MD_ROCK_S, 110, 1, prism(6, 0, 0, 40, 36, -8, 104, 170, 4000, M_ROCK, M_ROCKTOP));
    model(MD_ROCK_M, 170, 1, prism(6, 0, 0, 52, 46, -8, 176, 160, 9000, M_ROCK, M_ROCKTOP));
    model(MD_ROCK_L, 300, 2, prism(7, 0, 0, 72, 64, -8, 200, 190, 2000, M_ROCK, M_ROCKTOP),
          prism(5, 10, -6, 40, 36, 200, 300, 120, 7000, M_ROCK, M_ROCKTOP));
    // an arch: two stacks and a span, 12 m across under it
    model(MD_ARCH, 190, 3, prism(6, -112, 0, 30, 30, -8, 184, 220, 0, M_ROCK, M_ROCKTOP),
          prism(6, 112, 0, 30, 30, -8, 184, 220, 0, M_ROCK, M_ROCKTOP),
          box(-140, 184, -26, 140, 214, 26, 256, M_ROCK, M_ROCKTOP));
    // an island: a sandbank and two palms with round crowns
    model(MD_ISLAND, 260, 5, prism(7, 0, 0, 240, 200, -10, 22, 215, 3000, M_SAND, M_SAND),
          palm(-60, 30, 0), diamond(-60, 122, 30, 40, 10, 6, M_LEAF, M_LEAF),
          palm(70, -40, 0), diamond(70, 122, -40, 40, 10, 6, M_LEAF, M_LEAF));
    // rings to fly through: gold for points, green for the shield
    model(MD_RING, 72, 4, box(-58, -58, -4, -48, 58, 4, 256, M_GOLD, M_GOLD), box(48, -58, -4, 58, 58, 4, 256, M_GOLD, M_GOLD),
          box(-48, 48, -4, 48, 58, 4, 256, M_GOLD, M_GOLD), box(-48, -58, -4, 48, -48, 4, 256, M_GOLD, M_GOLD));
    model(MD_GRING, 72, 4, box(-58, -58, -4, -48, 58, 4, 256, M_GREEN, M_GREEN), box(48, -58, -4, 58, 58, 4, 256, M_GREEN, M_GREEN),
          box(-48, 48, -4, 48, 58, 4, 256, M_GREEN, M_GREEN), box(-48, -58, -4, 48, -48, 4, 256, M_GREEN, M_GREEN));
    // a depth-charge crate to pick up
    model(MD_PICK, 24, 1, box(-9, -9, -9, 9, 9, 9, 256, M_PICK, M_PICK));
    // the dredger: a barge, its deck, a tower, two turrets and its core at the bow
    model(MD_DREDGER, 340, 6,
          box(-160, -40, -100, 160, 48, 96, 236, M_STEEL, M_STEEL),
          box(-146, 48, -90, 146, 60, 84, 256, M_STRIPE, M_STRIPE),
          box(-48, 60, -70, 48, 170, -10, 200, M_STEEL, M_STRIPE),
          box(-124, 60, 30, -88, 86, 70, 200, M_TURRET, M_TURRET),
          box(88, 60, 30, 124, 86, 70, 200, M_TURRET, M_TURRET),
          box(-24, 4, 90, 24, 40, 104, 256, M_HOT, M_HOT));
    model(MD_ARM, 230, 2, box(-9, 0, 0, 9, 14, 220, 256, M_HATCH, M_HATCH), box(-18, -30, 200, 18, 0, 236, 256, M_STEEL, M_STEEL));
    model(MD_HATCH, 40, 1, box(-30, 0, 0, 30, 40, 8, 256, M_HATCH, M_HATCH));
}
