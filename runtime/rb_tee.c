/* Debug: NFS_RENDERER=both sends every Glide draw to the OpenGL and the Metal backend in the same
   process and compares their frames: the same scene at the same moment, so Metal can be checked
   against OpenGL pixel by pixel (scripted runs differ in timing between two separate runs).
   OpenGL owns the window and answers reads; Metal draws offscreen.
   NFS_TEE_EVERY=<n> (60): compare every n-th frame. Each comparison is one log line (mean and maximum
   difference per channel, share of pixels off by more than 8). With NFS_TEE_DUMP=<dir> a frame that
   differs by more than NFS_TEE_LIMIT (2.0 mean) is saved as gl_<frame>.ppm and mt_<frame>.ppm. */
#define RB_IMPL
#include "rbackend.h"
#include "rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAXT = 1 << 16 };
static int mt_id[MAXT];   /* Metal texture of each OpenGL texture id */
static int frame;

static void t_attach(void) { RB_GL.attach(); RB_METAL.attach(); }
static void t_invalidate(void) { RB_GL.invalidate(); RB_METAL.invalidate(); }
static void t_target(int *fw, int *fh, int *gw, int *gh) {
    int a, b, c, d;
    RB_METAL.target(&a, &b, &c, &d);
    RB_GL.target(fw, fh, gw, gh);
}
static void t_finish(void) { RB_GL.finish(); RB_METAL.finish(); }
static void t_set_state(const RbState *s) {
    RbState m = *s;
    for (int u = 0; u < 2; u++) if (m.t[u].tex > 0 && m.t[u].tex < MAXT) m.t[u].tex = mt_id[m.t[u].tex];
    RB_GL.set_state(s); RB_METAL.set_state(&m);
}
static void t_draw(int prim, const float *v, int n) { RB_GL.draw(prim, v, n); RB_METAL.draw(prim, v, n); }
static void t_clear(const float rgba[4], double depth, bool cd, bool dw) { RB_GL.clear(rgba, depth, cd, dw); RB_METAL.clear(rgba, depth, cd, dw); }
static void t_fog_table(const uint8_t t[64]) { RB_GL.fog_table(t); RB_METAL.fog_table(t); }
static int t_tex_new(void) {
    int g = RB_GL.tex_new(), m = RB_METAL.tex_new();
    if (g <= 0 || g >= MAXT) fatal("tee: texture id %d", g);
    mt_id[g] = m;
    return g;
}
static void t_tex_alloc(int id, int w, int h, int l) { RB_GL.tex_alloc(id, w, h, l); RB_METAL.tex_alloc(mt_id[id], w, h, l); }
static void t_tex_upload(int id, int l, int y, int w, int h, const uint8_t *p) { RB_GL.tex_upload(id, l, y, w, h, p); RB_METAL.tex_upload(mt_id[id], l, y, w, h, p); }
static void t_tex_levels(int id, int m) { RB_GL.tex_levels(id, m); RB_METAL.tex_levels(mt_id[id], m); }
static bool t_tex_read(int id, int w, int h, uint8_t *p) { return RB_GL.tex_read(id, w, h, p); }
static void t_read_target(uint8_t *p, int *fw, int *fh) { RB_GL.read_target(p, fw, fh); }
static void t_blit(const uint8_t *p, int x, int y, int w, int h, bool k, bool o, int ww, int wh) {
    RB_GL.blit(p, x, y, w, h, k, o, ww, wh); RB_METAL.blit(p, x, y, w, h, k, o, ww, wh);
}
static void dump(const char *dir, const char *tag, const uint8_t *px, int w, int h) {
    char path[1200]; snprintf(path, sizeof path, "%s/%s_%06d.ppm", dir, tag, frame);
    FILE *f = fopen(path, "wb"); if (!f) return;
    fprintf(f, "P6 %d %d 255\n", w, h);
    for (int y = h - 1; y >= 0; y--) for (int x = 0; x < w; x++) fwrite(px + ((size_t)y * w + x) * 4, 1, 3, f);
    fclose(f);
}
static void compare(void) {
    static int every = -1; static double limit; static const char *dir;
    if (every < 0) {
        const char *e = getenv("NFS_TEE_EVERY"); every = e && atoi(e) > 0 ? atoi(e) : 60;
        e = getenv("NFS_TEE_LIMIT"); limit = e ? atof(e) : 2.0; dir = getenv("NFS_TEE_DUMP");
    }
    if (frame % every) return;
    int gw, gh, mw, mh;
    RB_GL.target(&gw, &gh, &mw, &mh);
    size_t n = (size_t)gw * gh * 4;
    uint8_t *a = malloc(n), *b = malloc(n);
    RB_GL.read_target(a, &gw, &gh);
    RB_METAL.read_target(b, &mw, &mh);
    if (mw != gw || mh != gh) { LOG("tee frame %d: sizes differ: OpenGL %dx%d, Metal %dx%d", frame, gw, gh, mw, mh); free(a); free(b); return; }
    double sum[3] = {0}; int mx[3] = {0}; size_t off = 0, px = (size_t)gw * gh;
    for (size_t i = 0; i < px; i++) {
        int big = 0;
        for (int k = 0; k < 3; k++) {
            int d = abs(a[4 * i + k] - b[4 * i + k]);
            sum[k] += d; if (d > mx[k]) mx[k] = d; if (d > 8) big = 1;
        }
        off += big;
    }
    double mean = (sum[0] + sum[1] + sum[2]) / (3.0 * px);
    LOG("tee frame %d: mean diff %.3f (r %.3f g %.3f b %.3f), max %d/%d/%d, pixels off >8: %.4f%%",
        frame, mean, sum[0] / px, sum[1] / px, sum[2] / px, mx[0], mx[1], mx[2], 100.0 * off / px);
    if (dir && mean > limit) { dump(dir, "gl", a, gw, gh); dump(dir, "mt", b, gw, gh); }
    free(a); free(b);
}
static void t_present(void) {
    compare();
    frame++;
    RB_METAL.present();   /* hidden or not: Metal draws no drawable of its own here (the GL window owns it) */
    RB_GL.present();
}
const RbBackend RB_TEE = {"OpenGL + Metal (compare)", t_attach, t_invalidate, t_target, t_present, t_finish, t_set_state, t_draw, t_clear,
                          t_fog_table, t_tex_new, t_tex_alloc, t_tex_upload, t_tex_levels, t_tex_read, t_read_target, t_blit};
