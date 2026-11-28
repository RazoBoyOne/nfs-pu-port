/* OPENGL32 for the recompiled OpenGL THRASH driver: wgl* on SDL, gl* forwarded to the
   macOS OpenGL 2.1 compatibility context (fixed function, what the driver was written for). */
#include "rt.h"
#include <SDL3/SDL.h>
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <strings.h>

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
static __thread GLuint fbo, fbo_color, fbo_depth;
static __thread int fbo_w, fbo_h;
static void ensure_fbo(void) {
    int w, h; main_window_size(&w, &h);
    if (fbo && w == fbo_w && h == fbo_h) return;
    if (!fbo) { glGenFramebuffersEXT(1, &fbo); glGenRenderbuffersEXT(1, &fbo_color); glGenRenderbuffersEXT(1, &fbo_depth); }
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, fbo_color);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_RGBA8, w, h);
    glBindRenderbufferEXT(GL_RENDERBUFFER_EXT, fbo_depth);
    glRenderbufferStorageEXT(GL_RENDERBUFFER_EXT, GL_DEPTH24_STENCIL8_EXT, w, h);
    glBindFramebufferEXT(GL_FRAMEBUFFER_EXT, fbo);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_COLOR_ATTACHMENT0_EXT, GL_RENDERBUFFER_EXT, fbo_color);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_DEPTH_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, fbo_depth);
    glFramebufferRenderbufferEXT(GL_FRAMEBUFFER_EXT, GL_STENCIL_ATTACHMENT_EXT, GL_RENDERBUFFER_EXT, fbo_depth);
    GLenum st = glCheckFramebufferStatusEXT(GL_FRAMEBUFFER_EXT);
    if (st != GL_FRAMEBUFFER_COMPLETE_EXT) fatal("framebuffer incomplete: %#x", st);
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    glReadBuffer(GL_COLOR_ATTACHMENT0_EXT);
    fbo_w = w; fbo_h = h;
    LOG("render target %dx%d", w, h);
}
static void save_frame(void);
static void LOG_FPS(double f) { if (getenv("NFS_FPS")) LOG("fps %.1f", f); }
static void present(void) {
    save_frame();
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
    ensure_fbo();
    glDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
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
        SDL_GL_SetSwapInterval(0);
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
K(wglSwapIntervalEXT) { return SDL_GL_SetSwapInterval(0); }   /* never block: the game paces itself */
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
G(glScissor, 4, glScissor(a[0], a[1], a[2], a[3]))
G(glViewport, 4, glViewport(a[0], a[1], a[2], a[3]))
G(glHint, 2, glHint(a[0], a[1]))
G(glMatrixMode, 1, glMatrixMode(a[0]))
G(glLoadIdentity, 0, glLoadIdentity())
G(glOrtho, 12, glOrtho(D(a), D(a + 2), D(a + 4), D(a + 6), D(a + 8), D(a + 10)))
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
G(glReadPixels, 7, glReadPixels(a[0], a[1], a[2], a[3], a[4], a[5], P(a[6])))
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
G(glTexParameteri, 3, glTexParameteri(a[0], a[1], a[2]))
G(glTexEnvi, 3, glTexEnvi(a[0], a[1], a[2]))
G(glTexEnvf, 3, glTexEnvf(a[0], a[1], F(a[2])))
G(glTexImage2D, 9, glTexImage2D(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], P(a[8])))
G(glTexSubImage2D, 9, glTexSubImage2D(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], P(a[8])))
G(glDepthMask, 1, glDepthMask(a[0] & 255))
G(glStencilFunc, 3, glStencilFunc(a[0], a[1], a[2]))
G(glStencilOp, 3, glStencilOp(a[0], a[1], a[2]))
G(glLineWidth, 1, glLineWidth(F(a[0])))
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
