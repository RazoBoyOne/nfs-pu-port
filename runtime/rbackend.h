/* Render backend for the Glide layer (glide.c): everything that touches the GPU API.
   glide.c decodes the Glide calls, keeps the state, converts textures and batches vertices;
   a backend (OpenGL: glide_gl.c, Metal: metal.m) draws them. All calls come from the thread that
   holds the Glide lock. Coordinates are game pixels (top-left origin) unless noted. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { RB_NKEY = 29 };   /* fragment program key, see glide.c apply_state */
enum { RB_VF = 15 };     /* floats per vertex: x, y, z(0..65535), 1/w; r, g, b, a (0..255); s0, t0, q0; s1, t1, q1; fog (0..1) */
enum { RB_TRIANGLES, RB_LINES, RB_POINTS };

typedef struct RbTexUnit {
    int tex;                 /* backend texture id (0: unused) */
    bool min_linear, mag_linear, mip;
    int wrap_s, wrap_t;      /* 0 repeat, 1 clamp, 2 mirror */
    float scale[2];          /* s, t range of the texture (256 on the larger side) */
} RbTexUnit;

typedef struct RbState {
    int key[RB_NKEY];
    uint32_t blend[4];       /* Glide factors: rgb src, rgb dst, alpha src, alpha dst (4,0,4,0 = no blending) */
    bool mask_rgb, mask_a;
    int depth_mode;          /* 0 off; otherwise depth test on (the key says z or w buffer) */
    int depth_func;          /* Glide GR_CMP_* 0..7 */
    bool depth_write;
    int clip[4];             /* x0, y0, x1, y1 in game pixels, top-left origin */
    float res[2];            /* game resolution */
    RbTexUnit t[2];
    float fog_color[3], alpha_ref, chroma[3], bias;
} RbState;

/* target and frames */
void rb_attach(void);                              /* make the backend ready on this thread (cheap when it is) */
void rb_invalidate(void);                          /* next rb_attach does the full check */
void rb_target(int *fw, int *fh, int *gw, int *gh);   /* render target pixels, game pixels */
void rb_present(void);                             /* show the frame (HUD, pacing, screenshots) */
void rb_finish(void);

/* drawing */
void rb_set_state(const RbState *s);
void rb_draw(int prim, const float *verts, int n);
void rb_clear(const float rgba[4], double depth, bool clear_depth, bool depth_write);   /* inside the state's clip */
void rb_fog_table(const uint8_t table[64]);

/* textures: RGBA8 */
int  rb_tex_new(void);
void rb_tex_alloc(int id, int w, int h, int levels);                         /* undefined contents */
void rb_tex_upload(int id, int level, int y, int w, int h, const uint8_t *rgba);   /* rows y..y+h of a level */
void rb_tex_levels(int id, int max_level);                                    /* levels 0..max_level used */
bool rb_tex_read(int id, int w, int h, uint8_t *rgba);                       /* level 0, for debug dumps */

/* linear frame buffer */
void rb_read_target(uint8_t *rgba, int *fw, int *fh);   /* whole target, RGBA8, bottom row first */
/* an image at (x, y) in Glide window coordinates (origin_lower: y counts from the bottom, rows bottom up),
   straight into the target, no combiners; keyed: pixels with alpha 0 are skipped (point sampled) */
void rb_blit(const uint8_t *rgba, int x, int y, int w, int h, bool keyed, bool origin_lower, int win_w, int win_h);
