/* OPENGL32 for the recompiled OpenGL THRASH driver: wgl* on SDL, gl* forwarded to the
   macOS OpenGL 2.1 compatibility context (fixed function, what the driver was written for). */
#include "rt.h"
#include <SDL3/SDL.h>
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <strings.h>
#include <pthread.h>

#define K(name) static uint32_t name(CPU *c, const uint32_t *a)
static inline float F(uint32_t v) { float f; memcpy(&f, &v, 4); return f; }
static inline double D(const uint32_t *a) { uint64_t v = a[0] | (uint64_t)a[1] << 32; double d; memcpy(&d, &v, 8); return d; }
static inline void *P(uint32_t v) { return v ? MEM + v : NULL; }

SDL_Window *main_sdl_window(void);
static SDL_GLContext ctx_of[16];
static int nctx;

/* ---- wgl ---- */
typedef struct CtxReq { SDL_GLContext ctx; } CtxReq;
static void main_create_ctx(void *p) {
    CtxReq *r = p;
    SDL_Window *w = main_sdl_window();
    if (!w) fatal("wglCreateContext before a window exists");
    r->ctx = SDL_GL_CreateContext(w);
    if (!r->ctx) fatal("SDL_GL_CreateContext: %s", SDL_GetError());
    SDL_GL_MakeCurrent(w, NULL);   /* the guest thread makes it current */
}
K(wglCreateContext) {
    CtxReq r = {0};
    if (!SDL_RunOnMainThread(main_create_ctx, &r, true)) fatal("SDL_RunOnMainThread");
    if (nctx == 16) return 0;
    ctx_of[nctx] = r.ctx;
    LOG("OpenGL context created");
    return 0x60000 + nctx++;
}
static SDL_GLContext ctx_get(uint32_t h) { return h >= 0x60000 && h < 0x60000u + nctx ? ctx_of[h - 0x60000] : NULL; }
/* The game renders at its own resolution into an offscreen framebuffer; presenting scales it
   to the (Retina, resizable) window with the aspect ratio kept. */
void main_window_size(int *w, int *h);
static GLuint fbo, fbo_color, fbo_depth;
static int fbo_w, fbo_h;
/* Internal resolution: the game believes it renders at its display mode (e.g. 640x480), but the
   target is as large as the window's pixels allow (like nGlide's internal resolution on Windows).
   Viewport, scissor, line width and pixel reads are scaled. NFS_RENDER_SCALE=<k> forces a factor. */
static int game_w, game_h;
static uint32_t g_vp[4], g_sc[4];
static float g_lw = 1;
static bool have_vp, have_sc;
static inline double kx(void) { return game_w ? (double)fbo_w / game_w : 1; }
static inline double ky(void) { return game_h ? (double)fbo_h / game_h : 1; }
static void apply_vp(void) {
    if (have_vp) glViewport(lround(g_vp[0] * kx()), lround(g_vp[1] * ky()), lround((int)g_vp[2] * kx()), lround((int)g_vp[3] * ky()));
}
static void apply_sc(void) {
    if (have_sc) glScissor(lround(g_sc[0] * kx()), lround(g_sc[1] * ky()), lround((int)g_sc[2] * kx()), lround((int)g_sc[3] * ky()));
}
static void ensure_fbo(void) {
    int w, h; main_window_size(&w, &h);
    int ww = 0, wh = 0;
    SDL_GetWindowSizeInPixels(main_sdl_window(), &ww, &wh);
    double k = fmin((double)ww / w, (double)wh / h);
    const char *e = getenv("NFS_RENDER_SCALE");
    if (e && atof(e) > 0) k = atof(e);
    if (k < 1) k = 1;
    int tw = (int)lround(w * k), th = (int)lround(h * k);
    if (tw > 8192 || th > 8192) { double f = fmin(8192.0 / tw, 8192.0 / th); tw = (int)(tw * f); th = (int)(th * f); }
    if (fbo && w == game_w && h == game_h && tw == fbo_w && th == fbo_h) return;
    if (!fbo) { glGenFramebuffersEXT(1, &fbo); glGenRenderbuffersEXT(1, &fbo_color); glGenRenderbuffersEXT(1, &fbo_depth); }
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, fbo_color);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, tw, th);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, fbo_depth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, tw, th);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, fbo_color);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, fbo_depth);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, fbo_depth);
    GLenum st = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    if (st != GL_FRAMEBUFFER_COMPLETE_EXT) fatal("framebuffer incomplete: %#x", st);
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
    fbo_w = tw; fbo_h = th; game_w = w; game_h = h;
    apply_vp(); apply_sc();
    glLineWidth(g_lw * (float)kx());
    LOG("render target %dx%d for game resolution %dx%d", tw, th, w, h);
}
static void save_frame(void);
static int vsync_interval(void);

/* ---- performance HUD (default on; NFS_HUD=0 disables, Cmd+J toggles): FPS and a frame-time graph ---- */
volatile int hud_on = -1;
static float ft_hist[240]; static int ft_pos;
static const char *GLYPH[128];
static void glyphs_init(void) {   /* 3x5 bitmaps, rows top to bottom */
    GLYPH['0'] = "111101101101111"; GLYPH['1'] = "010110010010111"; GLYPH['2'] = "111001111100111";
    GLYPH['3'] = "111001111001111"; GLYPH['4'] = "101101111001001"; GLYPH['5'] = "111100111001111";
    GLYPH['6'] = "111100111101111"; GLYPH['7'] = "111001010010010"; GLYPH['8'] = "111101111101111";
    GLYPH['9'] = "111101111001111"; GLYPH['.'] = "000000000000010"; GLYPH['F'] = "111100110100100";
    GLYPH['P'] = "111101111100100"; GLYPH['S'] = "111100111001111"; GLYPH['m'] = "000000111111101";
    GLYPH['s'] = "000011010001110"; GLYPH[' '] = "000000000000000";
    GLYPH['C'] = "111100100100111"; GLYPH['U'] = "101101101101111"; GLYPH['G'] = "111100101101111";
    GLYPH['R'] = "110101110101101"; GLYPH['A'] = "010101111101101"; GLYPH['M'] = "101111111101101";
    GLYPH['B'] = "110101110101110"; GLYPH['%'] = "101001010100101"; GLYPH['x'] = "000101010101000";
    GLYPH['>'] = "100010001010100"; GLYPH['-'] = "000000111000000"; GLYPH[':'] = "000010000010000";
}
static void hud_text(float x, float y, float px, const char *t) {
    glBegin(GL_QUADS);
    for (; *t; t++, x += 4 * px) {
        const char *g = GLYPH[(unsigned char)*t & 127];
        if (!g) continue;
        for (int r = 0; r < 5; r++) for (int c = 0; c < 3; c++) if (g[r * 3 + c] == '1') {
            float x0 = x + c * px, y0 = y + r * px;
            glVertex2f(x0, y0); glVertex2f(x0 + px, y0); glVertex2f(x0 + px, y0 + px); glVertex2f(x0, y0 + px);
        }
    }
    glEnd();
}
static void hud_draw(int ww, int wh, float frame_ms) {
    if (hud_on < 0) { const char *e = getenv("NFS_HUD"); hud_on = !(e && *e == '0'); glyphs_init(); void stats_start(void); stats_start(); }
    ft_hist[ft_pos++ % 240] = frame_ms;
    if (getenv("NFS_FPS")) {   /* debug: every 240 frames, average / worst frame and hitch count */
        static float mx; static int hitches;
        if (frame_ms > mx) mx = frame_ms;
        if (frame_ms > 25) hitches++;
        if (ft_pos % 240 == 0) {
            float av = 0; for (int i = 0; i < 240; i++) av += ft_hist[i];
            LOG("frames: avg %.1f ms, worst %.1f ms, >25ms: %d", av / 240, mx, hitches);
            mx = 0; hitches = 0;
        }
    }
    if (!hud_on) return;
    float avg = 0; int n = ft_pos < 240 ? ft_pos : 240;
    for (int i = 0; i < n; i++) avg += ft_hist[i];
    avg = n ? avg / n : 0;
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, ww, wh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glMatrixMode(GL_TEXTURE); glPushMatrix(); glLoadIdentity();
    for (int u = 3; u >= 0; u--) { glActiveTexture(GL_TEXTURE0 + u); glDisable(GL_TEXTURE_2D); }
    glDisable(GL_DEPTH_TEST); glDisable(GL_ALPHA_TEST); glDisable(GL_FOG); glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_LIGHTING);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, ww, wh);
    float s = wh / 900.0f; if (s < 1) s = 1;
    float bx = 16 * s, by = 16 * s, bw = 330 * s, bh = 160 * s;
    glColor4f(0, 0, 0, 0.6f);
    glBegin(GL_QUADS); glVertex2f(bx, by); glVertex2f(bx + bw, by); glVertex2f(bx + bw, by + bh); glVertex2f(bx, by + bh); glEnd();
    char t[64];
    glColor4f(1, 1, 1, 1);
    snprintf(t, sizeof t, "FPS %.0f", avg > 0 ? 1000.0f / avg : 0.0f);
    hud_text(bx + 10 * s, by + 10 * s, 4 * s, t);
    snprintf(t, sizeof t, "%.1f ms", avg);
    hud_text(bx + 160 * s, by + 10 * s, 4 * s, t);
    /* graph: last 240 frames, 0..50 ms; guide lines at 8.3 ms (120 Hz) and 16.7 ms (60 Hz) */
    float gx = bx + 10 * s, gy = by + 40 * s, gw = bw - 20 * s, gh = 60 * s;
    glColor4f(1, 1, 1, 0.25f);
    glBegin(GL_LINES);
    for (int k = 0; k < 2; k++) { float ly = gy + gh - gh * (k ? 16.7f : 8.3f) / 50; glVertex2f(gx, ly); glVertex2f(gx + gw, ly); }
    glEnd();
    glBegin(GL_QUADS);
    for (int i = 0; i < n; i++) {
        float v = ft_hist[(ft_pos - n + i + 240) % 240];
        float h = gh * (v > 50 ? 50 : v) / 50;
        if (v <= 8.4f) glColor4f(0.3f, 1, 0.3f, 0.9f); else if (v <= 17) glColor4f(1, 1, 0.3f, 0.9f); else glColor4f(1, 0.3f, 0.3f, 0.9f);
        float x0 = gx + gw * i / 240, x1 = gx + gw * (i + 1) / 240;
        glVertex2f(x0, gy + gh - h); glVertex2f(x1, gy + gh - h); glVertex2f(x1, gy + gh); glVertex2f(x0, gy + gh);
    }
    glEnd();
    /* CPU / GPU / memory and the two resolutions */
    extern volatile float stat_cpu, stat_gpu, stat_ram_mb;
    glColor4f(1, 1, 1, 1);
    snprintf(t, sizeof t, "CPU %.0f%%  GPU %.0f%%  RAM %.0f MB", stat_cpu < 0 ? 0 : stat_cpu, stat_gpu < 0 ? 0 : stat_gpu, stat_ram_mb < 0 ? 0 : stat_ram_mb);
    hud_text(bx + 10 * s, by + 108 * s, 3 * s, t);
    snprintf(t, sizeof t, "%dx%d -> %dx%d", game_w, game_h, fbo_w, fbo_h);
    hud_text(bx + 10 * s, by + 132 * s, 3 * s, t);
    glMatrixMode(GL_TEXTURE); glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopAttrib();
    glActiveTexture(GL_TEXTURE0);
}
static void LOG_FPS(double f) { if (getenv("NFS_FPS")) LOG("fps %.1f", f); }
static void texstat_dump(void);
static void present(void) {
    save_frame();
    texstat_dump();
    int ww, wh;
    SDL_GetWindowSizeInPixels(main_sdl_window(), &ww, &wh);
    GLboolean sc = glIsEnabled(GL_SCISSOR_TEST);
    GLfloat cc[4]; glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, fbo);
    glBindFramebufferEXT(GL_DRAW_FRAMEBUFFER_EXT, 0);
    glDrawBuffer(GL_BACK);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    /* fit, keep aspect */
    int dw = ww, dh = (int)((long)ww * fbo_h / fbo_w);
    if (dh > wh) { dh = wh; dw = (int)((long)wh * fbo_w / fbo_h); }
    int dx = (ww - dw) / 2, dy = (wh - dh) / 2;
    glBlitFramebufferEXT(0, 0, fbo_w, fbo_h, dx, dy, dx + dw, dy + dh, GL_COLOR_BUFFER_BIT, GL_LINEAR);
    {
        static __thread uint64_t last_present;
        uint64_t tnow = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        hud_draw(ww, wh, last_present ? (tnow - last_present) / 1e6f : 0);
        last_present = tnow;
    }
    static int checks;
    if (getenv("NFS_SHOT") && checks++ % 300 == 299) {   /* debug: where on the window did the image land */
        glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, 0);
        glReadBuffer(GL_BACK);
        int minx = ww, miny = wh, maxx = -1, maxy = -1;
        uint8_t px[4];
        for (int y = 0; y < wh; y += 16) for (int x = 0; x < ww; x += 16) {
            glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
            if (px[0] | px[1] | px[2]) { if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y; }
        }
        LOG("window %dx%d px, image drawn at %d..%d x %d..%d", ww, wh, minx, maxx, miny, maxy);
        glBindFramebufferEXT(GL_READ_FRAMEBUFFER_EXT, fbo);
    }
    SDL_GL_SwapWindow(main_sdl_window());
    static __thread uint64_t t0; static __thread int n;
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (!t0) t0 = now;
    if (++n, now - t0 > 5000000000ull) { TRACE("fps %.1f", n * 1e9 / (now - t0)); LOG_FPS(n * 1e9 / (now - t0)); t0 = now; n = 0; }
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
    ensure_fbo();   /* follows window resizes and game mode changes */
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    apply_vp();     /* the window-sized blit changed the viewport */
    glClearColor(cc[0], cc[1], cc[2], cc[3]);
    if (sc) glEnable(GL_SCISSOR_TEST);
}
K(wglMakeCurrent) {
    SDL_GLContext x = a[1] ? ctx_get(a[1]) : NULL;
    if (a[1] && !x) return 0;
    if (!SDL_GL_MakeCurrent(main_sdl_window(), x)) { LOG("SDL_GL_MakeCurrent: %s", SDL_GetError()); return 0; }
    if (x) {
        const char *v = (const char *)glGetString(GL_VERSION);
        TRACE("wglMakeCurrent: GL %s on %s", v ? v : "?", (const char *)glGetString(GL_RENDERER));
        ensure_fbo();
        SDL_GL_SetSwapInterval(vsync_interval());
    }
    return 1;
}
K(wglDeleteContext) { SDL_GLContext x = ctx_get(a[0]); if (x) SDL_GL_DestroyContext(x); return 1; }
/* debug: NFS_SHOT=<dir> saves every 60th frame as a PPM (back buffer before the swap) */
static void save_frame(void) {
    static int frame;
    const char *dir = getenv("NFS_SHOT");
    if (!dir || frame++ % 60) return;
    GLint vp[4]; glGetIntegerv(GL_VIEWPORT, vp);
    int w = vp[2], h = vp[3];
    if (w <= 0 || h <= 0) return;
    uint8_t *px = malloc((size_t)w * h * 3);
    GLint rb; glGetIntegerv(GL_READ_BUFFER, &rb);
    glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px);
    glReadBuffer(rb);
    char path[1100]; snprintf(path, sizeof path, "%s/frame_%05d.ppm", dir, frame - 1);
    FILE *f = fopen(path, "wb");
    if (f) {
        fprintf(f, "P6 %d %d 255\n", w, h);
        for (int y = h - 1; y >= 0; y--) fwrite(px + (size_t)y * w * 3, 1, (size_t)w * 3, f);
        fclose(f);
    }
    free(px);
}
K(wglSwapBuffers) { present(); return 1; }
/* vsync on by default (even frame pacing on 60/120 Hz displays); NFS_VSYNC=0 turns it off */
static int vsync_interval(void) { const char *e = getenv("NFS_VSYNC"); return e && *e == '0' ? 0 : 1; }
K(wglSwapIntervalEXT) { return SDL_GL_SetSwapInterval(vsync_interval()); }
static uint32_t ext_str;
K(wglGetExtensionsStringEXT) { if (!ext_str) ext_str = host_strdup("WGL_EXT_swap_control"); return ext_str; }
K(wglGetExtensionsStringARB) { if (!ext_str) ext_str = host_strdup("WGL_EXT_swap_control"); return ext_str; }
K(wglGetProcAddress) {
    const char *n = gstr(a[0]);
    if (!strcmp(n, "wglCreateContextAttribsARB")) return 0;   /* legacy context only */
    uint32_t t = thunk_for("opengl32", n);
    if (!t) TRACE("wglGetProcAddress(%s): not available", n);
    return t;
}

/* ---- gl ---- */
static uint32_t gl_strings[8][2];
K(xglGetString) {
    for (int i = 0; i < 8; i++) if (gl_strings[i][0] == a[0]) return gl_strings[i][1];
    const char *s = (const char *)glGetString(a[0]);
    uint32_t g = host_strdup(s ? s : "");
    for (int i = 0; i < 8; i++) if (!gl_strings[i][0]) { gl_strings[i][0] = a[0]; gl_strings[i][1] = g; break; }
    return g;
}
#define G(name, n, call) K(x##name) { call; return 0; }
G(glColor4ubv, 1, glColor4ubv(P(a[0])))
G(glSecondaryColor3ubv, 1, glSecondaryColor3ubv(P(a[0])))
G(glTexCoord2f, 2, glTexCoord2f(F(a[0]), F(a[1])))
G(glTexCoord4f, 4, glTexCoord4f(F(a[0]), F(a[1]), F(a[2]), F(a[3])))
G(glVertex2f, 2, glVertex2f(F(a[0]), F(a[1])))
G(glVertex3f, 3, glVertex3f(F(a[0]), F(a[1]), F(a[2])))
G(glBegin, 1, glBegin(a[0]))
G(glEnd, 0, glEnd())
K(xglScissor) { memcpy(g_sc, a, 16); have_sc = true; apply_sc(); return 0; }
K(xglViewport) { memcpy(g_vp, a, 16); have_vp = true; apply_vp(); return 0; }
G(glHint, 2, glHint(a[0], a[1]))
G(glMatrixMode, 1, glMatrixMode(a[0]))
G(glLoadIdentity, 0, glLoadIdentity())
K(xglOrtho) {
    static __thread double last[6];
    double v[6] = {D(a), D(a + 2), D(a + 4), D(a + 6), D(a + 8), D(a + 10)};
    if (memcmp(last, v, sizeof v)) { memcpy(last, v, sizeof v); LOG("glOrtho %g %g %g %g %g %g", v[0], v[1], v[2], v[3], v[4], v[5]); }
    glOrtho(v[0], v[1], v[2], v[3], v[4], v[5]);
    return 0;
}
G(glScalef, 3, glScalef(F(a[0]), F(a[1]), F(a[2])))
G(glClearDepth, 2, glClearDepth(D(a)))
G(glDepthRange, 4, glDepthRange(D(a), D(a + 2)))
G(glClear, 1, glClear(a[0]))
/* Front-buffer rendering (the driver draws movies/2D straight to GL_FRONT) is not shown by the
   macOS GL (it composites the back buffer only): draw to the back buffer and present on flush. */
static __thread bool front_mode;
K(xglDrawBuffer) {
    front_mode = a[0] == GL_FRONT || a[0] == GL_FRONT_AND_BACK;
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);   /* front/back both mean the offscreen target */
    return 0;
}
K(xglReadBuffer) { glReadBuffer(GL_COLOR_ATTACHMENT0_EXT); return 0; }
/* front-buffer drawing: show it at most once per 8 ms (flushes come many times per frame) */
static void present_front(void) {
    static __thread uint64_t last;
    if (!front_mode) return;
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (now - last < 8000000) return;
    last = now;
    present();
}
K(xglFlush) { glFlush(); present_front(); return 0; }
K(xglFinish) { glFinish(); present_front(); return 0; }
/* reads come in game pixels: read the scaled region and sample it back down */
static int px_bytes(GLenum fmt, GLenum type) {
    int comps = fmt == GL_RGBA || fmt == GL_BGRA ? 4 : fmt == GL_RGB || fmt == GL_BGR ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2 : 1;
    switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: return comps;
    case GL_UNSIGNED_SHORT: case GL_SHORT: return 2 * comps;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT: return 4 * comps;
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV: return 4;
    default: return 2;   /* packed 16-bit formats */
    }
}
K(xglReadPixels) {
    int x = a[0], y = a[1], w = a[2], h = a[3];
    if (fbo_w == game_w && fbo_h == game_h) { glReadPixels(x, y, w, h, a[4], a[5], P(a[6])); return 0; }
    int bpp = px_bytes(a[4], a[5]);
    GLint align = 4; glGetIntegerv(GL_PACK_ALIGNMENT, &align);
    int sx0 = (int)lround(x * kx()), sy0 = (int)lround(y * ky()), sw = (int)lround(w * kx()), sh = (int)lround(h * ky());
    if (sw <= 0 || sh <= 0 || w <= 0 || h <= 0) return 0;
    uint8_t *tmp = malloc((size_t)sw * sh * bpp);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(sx0, sy0, sw, sh, a[4], a[5], tmp);
    glPixelStorei(GL_PACK_ALIGNMENT, align);
    int stride = (w * bpp + align - 1) / align * align;
    uint8_t *out = P(a[6]);
    for (int r = 0; r < h; r++) {
        int srow = (int)((r + 0.5) * sh / h); if (srow >= sh) srow = sh - 1;
        for (int col = 0; col < w; col++) {
            int scol = (int)((col + 0.5) * sw / w); if (scol >= sw) scol = sw - 1;
            memcpy(out + (size_t)r * stride + col * bpp, tmp + ((size_t)srow * sw + scol) * bpp, bpp);
        }
    }
    free(tmp);
    return 0;
}
G(glEnable, 1, glEnable(a[0]))
G(glDisable, 1, glDisable(a[0]))
G(glBindTexture, 2, glBindTexture(a[0], a[1]))
G(glDeleteTextures, 2, glDeleteTextures(a[0], P(a[1])))
G(glFrontFace, 1, glFrontFace(a[0]))
G(glClearColor, 4, glClearColor(F(a[0]), F(a[1]), F(a[2]), F(a[3])))
G(glShadeModel, 1, glShadeModel(a[0]))
G(glFogf, 2, glFogf(a[0], F(a[1])))
G(glFogfv, 2, glFogfv(a[0], P(a[1])))
G(glFogi, 2, glFogi(a[0], a[1]))
G(glFogCoordf, 1, glFogCoordf(F(a[0])))
G(glDepthFunc, 1, glDepthFunc(a[0]))
G(glAlphaFunc, 2, glAlphaFunc(a[0], F(a[1])))
G(glBlendFunc, 2, glBlendFunc(a[0], a[1]))
/* Texture filtering fix (like the community patch's nfs5.ini Filtering=1): the game asks for
   GL_NEAREST (point sampling) on many textures; force bilinear. */
static int force_filter = -1;
static int filtering_enabled(void) {
    if (force_filter >= 0) return force_filter;
    force_filter = 1;
    char p[2048]; host_path("nfs5.ini", p, sizeof p);
    FILE *f = fopen(p, "r");
    if (f) {
        char line[256];
        while (fgets(line, sizeof line, f)) if (!strncasecmp(line, "Filtering=", 10)) force_filter = atoi(line + 10) != 0;
        fclose(f);
    }
    const char *e = getenv("NFS_FILTERING");
    if (e) force_filter = atoi(e) != 0;
    LOG("texture filtering fix: %s", force_filter ? "on" : "off");
    return force_filter;
}
K(xglTexParameteri) {
    uint32_t v = a[2];
    if (filtering_enabled() && (a[1] == GL_TEXTURE_MAG_FILTER || a[1] == GL_TEXTURE_MIN_FILTER)) {
        if (v == GL_NEAREST) v = GL_LINEAR;
        else if (v == GL_NEAREST_MIPMAP_NEAREST) v = GL_LINEAR_MIPMAP_NEAREST;
        else if (v == GL_NEAREST_MIPMAP_LINEAR) v = GL_LINEAR_MIPMAP_LINEAR;
    }
    glTexParameteri(a[0], a[1], v);
    return 0;
}
G(glTexEnvi, 3, glTexEnvi(a[0], a[1], a[2]))
G(glTexEnvf, 3, glTexEnvf(a[0], a[1], F(a[2])))
/* anisotropic filtering (16x) on every texture: sharp textures at grazing angles */
/* debug: NFS_TEXSTATS=1 logs a histogram of uploads (call, level, size, format) every 10 s (from swaps) */
static int texstat_on = -1;
static struct { char what; uint32_t level, w, h, fmt, n; } tst[256];
static int ntst;
static pthread_mutex_t tst_lock = PTHREAD_MUTEX_INITIALIZER;
static void texstat(const char *what, uint32_t level, uint32_t w, uint32_t h, uint32_t fmt) {
    if (texstat_on < 0) texstat_on = getenv("NFS_TEXSTATS") != NULL;
    if (!texstat_on) return;
    pthread_mutex_lock(&tst_lock);
    int i;
    for (i = 0; i < ntst; i++) if (tst[i].what == what[0] && tst[i].level == level && tst[i].w == w && tst[i].h == h && tst[i].fmt == fmt) break;
    if (i == ntst && ntst < 256) { tst[ntst].what = what[0]; tst[ntst].level = level; tst[ntst].w = w; tst[ntst].h = h; tst[ntst].fmt = fmt; tst[ntst].n = 0; ntst++; }
    if (i < 256) tst[i].n++;
    pthread_mutex_unlock(&tst_lock);
}
static void texstat_dump(void) {
    static uint64_t last;
    if (texstat_on != 1) return;
    uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (now - last < 10000000000ull) return;
    last = now;
    pthread_mutex_lock(&tst_lock);
    LOG("texture uploads so far:");
    for (int k = 0; k < ntst; k++) LOG("  %s level %u %ux%u fmt %#x: %u", tst[k].what == 'I' ? "TexImage" : "TexSubImage", tst[k].level, tst[k].w, tst[k].h, tst[k].fmt, tst[k].n);
    pthread_mutex_unlock(&tst_lock);
}
/* debug: NFS_TEXDUMP=<dir> writes every uploaded texture (decoded by GL) as PPM */
static void texdump(uint32_t w, uint32_t h, uint32_t ifmt, uint32_t fmt, uint32_t type) {
    static const char *dir; static int n;
    if (!dir && !(dir = getenv("NFS_TEXDUMP"))) return;
    if (w < 32 || h < 32 || n > 3000) return;
    uint8_t *px = malloc((size_t)w * h * 4);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    char path[1200]; snprintf(path, sizeof path, "%s/tex_%04d_%ux%u_if%x_f%x_t%x.ppm", dir, n++, w, h, ifmt, fmt, type);
    FILE *f = fopen(path, "wb");
    if (f) { fprintf(f, "P6 %u %u 255\n", w, h); for (size_t i = 0; i < (size_t)w * h; i++) fwrite(px + 4 * i, 1, 3, f); fclose(f); }
    free(px);
}
K(xglTexImage2D) {
    texstat("I", a[1], a[3], a[4], a[2]);
    glTexImage2D(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], P(a[8]));
    if (a[1] == 0 && a[8]) texdump(a[3], a[4], a[2], a[6], a[7]);
    if (a[1] == 0 && filtering_enabled()) {
        static __thread GLfloat maxa = -1;
        if (maxa < 0) { maxa = 1; glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maxa); if (maxa > 16) maxa = 16; }
        glTexParameterf(a[0], GL_TEXTURE_MAX_ANISOTROPY_EXT, maxa);
    }
    return 0;
}
K(xglTexSubImage2D) {
    texstat("S", a[1], a[4], a[5], a[6]);
    glTexSubImage2D(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], P(a[8]));
    if (a[1] == 0 && a[2] == 0 && a[3] == 0) {
        GLint tw = 0, th = 0, ifmt = 0;
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &tw);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &th);
        glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_INTERNAL_FORMAT, &ifmt);
        if (getenv("NFS_TEXDUMP") && tw == (GLint)a[4] && th == (GLint)a[5]) texdump(a[4], a[5], ifmt, a[6], a[7]);
    }
    return 0;
}
G(glDepthMask, 1, glDepthMask(a[0] & 255))
G(glStencilFunc, 3, glStencilFunc(a[0], a[1], a[2]))
G(glStencilOp, 3, glStencilOp(a[0], a[1], a[2]))
K(xglLineWidth) { g_lw = F(a[0]); glLineWidth(g_lw * (float)kx()); return 0; }
G(glGenTextures, 2, glGenTextures(a[0], P(a[1])))
G(glActiveTexture, 1, glActiveTexture(a[0]))
G(glMultiTexCoord2f, 3, glMultiTexCoord2f(a[0], F(a[1]), F(a[2])))
G(glMultiTexCoord4f, 5, glMultiTexCoord4f(a[0], F(a[1]), F(a[2]), F(a[3]), F(a[4])))
K(xglGetError) { return glGetError(); }
K(xglGetIntegerv) { glGetIntegerv(a[0], P(a[1])); return 0; }

#define S(n, k) {"opengl32", #n, x##n, k, false}
#define W(n, k) {"opengl32", #n, n, k, false}
static const Import T[] = {
    W(wglCreateContext, 1), W(wglMakeCurrent, 2), W(wglDeleteContext, 1), W(wglSwapBuffers, 1),
    W(wglGetProcAddress, 1), W(wglSwapIntervalEXT, 1), W(wglGetExtensionsStringEXT, 0), W(wglGetExtensionsStringARB, 1),
    S(glGetString, 1), S(glColor4ubv, 1), S(glSecondaryColor3ubv, 1), S(glTexCoord2f, 2), S(glTexCoord4f, 4),
    S(glVertex2f, 2), S(glVertex3f, 3), S(glBegin, 1), S(glEnd, 0), S(glScissor, 4), S(glViewport, 4),
    S(glHint, 2), S(glMatrixMode, 1), S(glLoadIdentity, 0), S(glOrtho, 12), S(glScalef, 3), S(glClearDepth, 2),
    S(glDepthRange, 4), S(glClear, 1), S(glFlush, 0), S(glFinish, 0), S(glReadBuffer, 1), S(glDrawBuffer, 1),
    S(glReadPixels, 7), S(glEnable, 1), S(glDisable, 1), S(glBindTexture, 2), S(glDeleteTextures, 2),
    S(glFrontFace, 1), S(glClearColor, 4), S(glShadeModel, 1), S(glFogf, 2), S(glFogfv, 2), S(glFogi, 2),
    S(glFogCoordf, 1), S(glDepthFunc, 1), S(glAlphaFunc, 2), S(glBlendFunc, 2), S(glTexParameteri, 3),
    S(glTexEnvi, 3), S(glTexEnvf, 3), S(glTexImage2D, 9), S(glTexSubImage2D, 9), S(glDepthMask, 1),
    S(glStencilFunc, 3), S(glStencilOp, 3), S(glLineWidth, 1), S(glGenTextures, 2), S(glActiveTexture, 1),
    S(glMultiTexCoord2f, 3), S(glMultiTexCoord4f, 5), S(glGetError, 0), S(glGetIntegerv, 2),
    /* extension names the driver may ask for with a suffix */
    {"opengl32", "glFogCoordfEXT", xglFogCoordf, 1}, {"opengl32", "glSecondaryColor3ubvEXT", xglSecondaryColor3ubv, 1},
    {"opengl32", "glActiveTextureARB", xglActiveTexture, 1}, {"opengl32", "glMultiTexCoord2fARB", xglMultiTexCoord2f, 3},
    {"opengl32", "glMultiTexCoord4fARB", xglMultiTexCoord4f, 5},
};
void gl_init(void) { register_imports(T, sizeof T / sizeof T[0]); }

/* ---- shared with the Glide layer (glide.c): one GL context on the render thread, same offscreen target ---- */
/* Glide has no notion of a current context and the driver calls it from several threads:
   glide.c serializes all calls; here the context follows the calling thread. */
static SDL_GLContext glide_ctx;
static pthread_t glide_owner;
static bool glide_owned;
void glide_gl_attach(void) {
    if (!glide_ctx) {
        CtxReq r = {0};
        if (!SDL_RunOnMainThread(main_create_ctx, &r, true)) fatal("SDL_RunOnMainThread");
        glide_ctx = r.ctx;
        LOG("OpenGL context created (Glide)");
    }
    if (!glide_owned || !pthread_equal(glide_owner, pthread_self())) {
        if (!SDL_GL_MakeCurrent(main_sdl_window(), glide_ctx)) fatal("SDL_GL_MakeCurrent: %s", SDL_GetError());
        SDL_GL_SetSwapInterval(vsync_interval());
        glide_owner = pthread_self(); glide_owned = true;
    }
    ensure_fbo();
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
}
void glide_gl_present(void) { present(); }
void glide_gl_target(int *fw, int *fh, int *gw, int *gh) { ensure_fbo(); *fw = fbo_w; *fh = fbo_h; *gw = game_w; *gh = game_h; }
