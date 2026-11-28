/* Performance HUD (Cmd+J): system info, FPS, frame-time line graph, CPU/GPU/memory.
   Text is rendered with CoreText (system font) into cached GL textures. Drawn on the window's
   back buffer after the game image, all GL state saved and restored. */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL3/SDL.h>
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#include <OpenGL/glext.h>
#include <CoreText/CoreText.h>
#include <CoreGraphics/CoreGraphics.h>
#include <sys/sysctl.h>
#include <math.h>

extern volatile float stat_cpu, stat_gpu, stat_ram_mb;
SDL_Window *main_sdl_window(void);

/* ---------------- text ---------------- */
typedef struct TextTex { char key[96]; GLuint id; int w, h; uint64_t used; } TextTex;
#define NTEXT 64
static TextTex texts[NTEXT];
static uint64_t text_clock;

static TextTex *text_tex(const char *s, float size, bool bold) {
    char key[96]; snprintf(key, sizeof key, "%c%.0f|%s", bold ? 'b' : 'r', size, s);
    TextTex *slot = &texts[0];
    for (int i = 0; i < NTEXT; i++) {
        if (texts[i].id && !strcmp(texts[i].key, key)) { texts[i].used = ++text_clock; return &texts[i]; }
        if (texts[i].used < slot->used) slot = &texts[i];
    }
    CTFontRef font = CTFontCreateUIFontForLanguage(bold ? kCTFontUIFontEmphasizedSystem : kCTFontUIFontSystem, size, NULL);
    CFStringRef str = CFStringCreateWithCString(NULL, s, kCFStringEncodingUTF8);
    CFStringRef keys[] = {kCTFontAttributeName, kCTForegroundColorFromContextAttributeName};
    CFTypeRef vals[] = {font, kCFBooleanTrue};
    CFDictionaryRef attr = CFDictionaryCreate(NULL, (const void **)keys, (const void **)vals, 2,
                                              &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    CFAttributedStringRef as = CFAttributedStringCreate(NULL, str, attr);
    CTLineRef line = CTLineCreateWithAttributedString(as);
    CGFloat asc, desc, lead;
    double width = CTLineGetTypographicBounds(line, &asc, &desc, &lead);
    int w = (int)ceil(width) + 2, h = (int)ceil(asc + desc) + 2;
    uint8_t *px = calloc((size_t)w * h, 4);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    CGContextRef cg = CGBitmapContextCreate(px, w, h, 8, w * 4, cs, (CGBitmapInfo)kCGImageAlphaPremultipliedLast);
    CGContextSetShouldSmoothFonts(cg, false);
    CGContextSetRGBFillColor(cg, 1, 1, 1, 1);
    CGContextSetTextPosition(cg, 1, desc + 1);
    CTLineDraw(line, cg);
    if (!slot->id) glGenTextures(1, &slot->id);
    glBindTexture(GL_TEXTURE_2D, slot->id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CGContextRelease(cg); CGColorSpaceRelease(cs); free(px);
    CFRelease(line); CFRelease(as); CFRelease(attr); CFRelease(str); CFRelease(font);
    snprintf(slot->key, sizeof slot->key, "%s", key);
    slot->w = w; slot->h = h; slot->used = ++text_clock;
    return slot;
}
/* draws text with its top-left at (x, y); returns the width */
static float text(float x, float y, const char *s, float size, bool bold, float r, float g, float b, float a) {
    TextTex *t = text_tex(s, size, bold);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, t->id);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);   /* premultiplied */
    glColor4f(r * a, g * a, b * a, a);
    glBegin(GL_QUADS);
    glTexCoord2f(0, 0); glVertex2f(x, y); glTexCoord2f(1, 0); glVertex2f(x + t->w, y);
    glTexCoord2f(1, 1); glVertex2f(x + t->w, y + t->h); glTexCoord2f(0, 1); glVertex2f(x, y + t->h);
    glEnd();
    glDisable(GL_TEXTURE_2D);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    return t->w;
}
static float text_w(const char *s, float size, bool bold) { return text_tex(s, size, bold)->w; }

/* ---------------- shapes ---------------- */
static void rect(float x, float y, float w, float h, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS); glVertex2f(x, y); glVertex2f(x + w, y); glVertex2f(x + w, y + h); glVertex2f(x, y + h); glEnd();
}
static void rounded(float x, float y, float w, float h, float rad, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(x + w / 2, y + h / 2);
    const float cx[4] = {x + w - rad, x + rad, x + rad, x + w - rad}, cy[4] = {y + rad, y + rad, y + h - rad, y + h - rad};
    for (int c = 0; c < 4; c++)
        for (int k = 0; k <= 8; k++) {
            float ang = (float)M_PI / 2 * (c + k / 8.0f);
            glVertex2f(cx[c] + cosf(ang) * rad, cy[c] - sinf(ang) * rad);
        }
    glVertex2f(x + w - rad + rad, y + rad);
    glEnd();
}
static void frame_color(float ms, float a) {   /* green up to 120 Hz, yellow to 60 Hz, red beyond */
    if (ms <= 8.4f) glColor4f(0.35f, 0.95f, 0.55f, a);
    else if (ms <= 16.8f) glColor4f(1.0f, 0.85f, 0.3f, a);
    else glColor4f(1.0f, 0.38f, 0.33f, a);
}

/* ---------------- system info (once) ---------------- */
static char chip[64], os[32], gpu[96], refresh[16];
static void sysinfo(void) {
    if (chip[0]) return;
    size_t n = sizeof chip; if (sysctlbyname("machdep.cpu.brand_string", chip, &n, NULL, 0)) strcpy(chip, "Mac");
    char v[32]; n = sizeof v;
    snprintf(os, sizeof os, "macOS %s", sysctlbyname("kern.osproductversion", v, &n, NULL, 0) ? "?" : v);
    const char *r = (const char *)glGetString(GL_RENDERER);
    snprintf(gpu, sizeof gpu, "%s", r ? r : "GPU");
    const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(main_sdl_window()));
    snprintf(refresh, sizeof refresh, "%.0f Hz", dm ? dm->refresh_rate : 60.0f);
}

/* ---------------- HUD ---------------- */
void hud_render(int ww, int wh, const float *hist, int n, int pos, int cap, float avg_ms,
                int game_w, int game_h, int fbo_w, int fbo_h, const char *pipeline) {
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION); glPushMatrix(); glLoadIdentity(); glOrtho(0, ww, wh, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW); glPushMatrix(); glLoadIdentity();
    glMatrixMode(GL_TEXTURE); glPushMatrix(); glLoadIdentity();
    glUseProgram(0);
    for (int u = 3; u >= 0; u--) { glActiveTexture(GL_TEXTURE0 + u); glDisable(GL_TEXTURE_2D); }
    glDisable(GL_DEPTH_TEST); glDisable(GL_ALPHA_TEST); glDisable(GL_FOG); glDisable(GL_CULL_FACE);
    glDisable(GL_SCISSOR_TEST); glDisable(GL_STENCIL_TEST); glDisable(GL_LIGHTING);
    glEnable(GL_BLEND); glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glViewport(0, 0, ww, wh);
    sysinfo();

    float s = wh / 1100.0f; if (s < 1) s = 1;
    float X = 18 * s, Y = 18 * s, W = 380 * s, pad = 14 * s;
    float H = 288 * s;
    rounded(X, Y, W, H, 14 * s, 0.07f, 0.07f, 0.09f, 0.72f);
    float x = X + pad, y = Y + pad;
    char buf[160];

    /* system */
    snprintf(buf, sizeof buf, "%s  ·  %s", chip, os);
    text(x, y, buf, 13 * s, true, 1, 1, 1, 0.95f); y += 19 * s;
    snprintf(buf, sizeof buf, "%s  ·  %s  ·  %s", pipeline, gpu, refresh);
    text(x, y, buf, 11 * s, false, 0.75f, 0.78f, 0.85f, 0.95f); y += 24 * s;

    /* FPS */
    float fps = avg_ms > 0 ? 1000.0f / avg_ms : 0;
    snprintf(buf, sizeof buf, "%.0f", fps);
    float fw = text(x, y, buf, 34 * s, true, 1, 1, 1, 1);
    text(x + fw + 6 * s, y + 18 * s, "FPS", 13 * s, true, 0.7f, 0.72f, 0.78f, 1);
    snprintf(buf, sizeof buf, "%.2f ms", avg_ms);
    text(X + W - pad - text_w(buf, 15 * s, false), y + 14 * s, buf, 15 * s, false, 0.9f, 0.9f, 0.95f, 1);
    y += 48 * s;

    /* frame-time graph: 0..33 ms, guide lines at 8.3 (120 Hz) and 16.7 (60 Hz) */
    float gx = x, gy = y, gw = W - 2 * pad, gh = 70 * s, top = 33.3f;
    rect(gx, gy, gw, gh, 1, 1, 1, 0.04f);
    const float guides[2] = {8.33f, 16.67f}; const char *gl[2] = {"120", "60"};
    for (int k = 0; k < 2; k++) {
        float ly = gy + gh - gh * guides[k] / top;
        glColor4f(1, 1, 1, 0.18f); glLineWidth(1 * s);
        glBegin(GL_LINES); glVertex2f(gx, ly); glVertex2f(gx + gw, ly); glEnd();
        text(gx + gw - text_w(gl[k], 9 * s, false) - 3 * s, ly - 12 * s, gl[k], 9 * s, false, 1, 1, 1, 0.45f);
    }
    if (n > 1) {
        glBegin(GL_QUAD_STRIP);   /* soft fill under the line */
        for (int i = 0; i < n; i++) {
            float v = hist[(pos - n + i + cap) % cap]; if (v > top) v = top;
            float px = gx + gw * i / (cap - 1), py = gy + gh - gh * v / top;
            frame_color(v, 0.16f); glVertex2f(px, gy + gh); glVertex2f(px, py);
        }
        glEnd();
        glEnable(GL_LINE_SMOOTH); glHint(GL_LINE_SMOOTH_HINT, GL_NICEST); glLineWidth(2.0f * s);
        glBegin(GL_LINE_STRIP);
        for (int i = 0; i < n; i++) {
            float v = hist[(pos - n + i + cap) % cap]; if (v > top) v = top;
            frame_color(v, 0.95f);
            glVertex2f(gx + gw * i / (cap - 1), gy + gh - gh * v / top);
        }
        glEnd();
        glDisable(GL_LINE_SMOOTH);
    }
    y += gh + 14 * s;

    /* load bars */
    struct { const char *name; float val, max; const char *unit; } bars[3] = {
        {"CPU", stat_cpu < 0 ? 0 : stat_cpu, 400, "%"}, {"GPU", stat_gpu < 0 ? 0 : stat_gpu, 100, "%"},
        {"RAM", stat_ram_mb < 0 ? 0 : stat_ram_mb, 4096, " MB"}};
    for (int b = 0; b < 3; b++) {
        text(x, y, bars[b].name, 11 * s, true, 0.75f, 0.78f, 0.85f, 1);
        float bx = x + 40 * s, bw = gw - 40 * s - 80 * s, bh = 7 * s, byy = y + 5 * s;
        rect(bx, byy, bw, bh, 1, 1, 1, 0.08f);
        float f = bars[b].val / bars[b].max; if (f > 1) f = 1;
        rect(bx, byy, bw * f, bh, 0.38f, 0.72f, 1.0f, 0.9f);
        snprintf(buf, sizeof buf, "%.0f%s", bars[b].val, bars[b].unit);
        text(X + W - pad - text_w(buf, 11 * s, false), y, buf, 11 * s, false, 1, 1, 1, 0.9f);
        y += 18 * s;
    }
    y += 4 * s;
    snprintf(buf, sizeof buf, "Game %d×%d   →   Render %d×%d", game_w, game_h, fbo_w, fbo_h);
    text(x, y, buf, 11 * s, false, 0.75f, 0.78f, 0.85f, 1);

    glMatrixMode(GL_TEXTURE); glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopAttrib();
    glActiveTexture(GL_TEXTURE0);
}
