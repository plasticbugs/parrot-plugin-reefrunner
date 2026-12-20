// render.h -- Reef Runner's picture: solids made of convex parts, flat
// shaded, sorted far to near and filled into a canvas (lib/poly), with the
// sky, the sea and the HUD. Plain C on lib/fix3d: no floats, no SDK, the
// same pixels on the cart, the computer and the bench.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "fix3d/fix3d.h"
#include "poly/poly.h"

#define U 256                               // world units a metre (1/256 m)
#define VIEW_H 184                          // the 3D picture's rows; the HUD has the last cell row
#define HORIZON 72                          // the sea's edge, on the 8-pixel grid

// the console's colours (vdp.h's numbers)
enum { K_BLACK = 1, K_MGREEN, K_LGREEN, K_DBLUE, K_LBLUE, K_DRED, K_CYAN, K_MRED, K_LRED,
       K_DYELLOW, K_LYELLOW, K_DGREEN, K_MAGENTA, K_GRAY, K_WHITE };

// a material: the colour of a face in the light, and turned away from it
typedef struct { uint8_t lit, shade; } mat_t;
enum { M_HULL, M_DECK, M_CANOPY, M_FIN, M_ROCK, M_ROCKTOP, M_SAND, M_TRUNK, M_LEAF, M_GOLD, M_GREEN,
       M_JELLY, M_CORE, M_TENT, M_CRAB, M_CLAW, M_EYE, M_BOAT, M_STEEL, M_STRIPE, M_HATCH, M_TURRET,
       M_PICK, M_HOT, M_NMAT };
extern const mat_t mats[M_NMAT];

// a convex part: its corners (model units, 1/16 m) and faces (corners in
// order round the face, each face's normal outward, Q14)
#define PART_V 16
#define PART_F 12
typedef struct { uint8_t n, mat; uint8_t v[8]; int16_t nx, ny, nz; } face_t;
typedef struct { uint8_t nv, nf; int16_t v[PART_V][3]; face_t f[PART_F]; } part_t;
typedef struct { const part_t *part[8]; uint8_t n; int16_t radius; } model_t;   // radius: metres x 16

// a rotation, Q14
typedef struct { int32_t m[3][3]; } rot_t;
void rot_ypr(rot_t *r, uint16_t yaw, uint16_t pitch, uint16_t roll);   // roll about z, then pitch (nose up) about x, then yaw

// one picture
void render_begin(uint8_t *canvas, const fx3_cam *cam, uint16_t roll);
void render_background(int32_t cam_z);                  // the sky, its clouds, the sea and its whitecaps
void render_water(int32_t x, int32_t z, int32_t hw, int32_t hd, uint8_t colour);   // a patch on the sea (a shadow), after the background
void render_model(const model_t *m, fx3_v pos, const rot_t *r, int flash);   // flash: drawn white
void render_ball(fx3_v pos, int32_t radius, uint8_t colour, int sides, uint16_t turn);   // a disc facing the camera
void render_flush(void);                                // the solids, far to near
void render_cross(fx3_v at, uint8_t colour);            // the aim mark, over the 3D picture
// the HUD row and text: whole pixels
void render_rect(int x, int y, int w, int h, uint8_t colour);
void render_text(int x, int y, const char *s, uint8_t colour);
void render_box_text(int row, const char *s, uint8_t fg, uint8_t bg);   // a line centred in a band of cells

typedef struct { uint32_t parts, faces, culled; } render_stats_t;
extern render_stats_t render_stats;
