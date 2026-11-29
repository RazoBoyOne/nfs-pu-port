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

extern volatile float stat_cpu, stat_gpu, stat_ram_mb, stat_game_w, stat_sys_w, stat_cpu_c, stat_gpu_c;
SDL_Window *main_sdl_window(void);

/* ---------------- text ---------------- */
/* SF Mono (the system monospaced face), falling back to Menlo */
static CTFontRef mono_font(float size, bool bold) {
    const char *names[] = {bold ? "Menlo-Bold" : "Menlo-Regular", bold ? "SFMono-Semibold" : "SFMono-Regular"};   /* terminal face first */
    for (int i = 0; i < 2; i++) {
        CFStringRef n = CFStringCreateWithCString(NULL, names[i], kCFStringEncodingUTF8);
        CTFontRef f = CTFontCreateWithName(n, size, NULL);
        CFRelease(n);
        CFStringRef got = CTFontCopyPostScriptName(f);
        char buf[64] = ""; CFStringGetCString(got, buf, sizeof buf, kCFStringEncodingUTF8); CFRelease(got);
        if (!strncmp(buf, names[i], 6)) return f;
        CFRelease(f);
    }
    return CTFontCreateUIFontForLanguage(kCTFontUIFontUserFixedPitch, size, NULL);
}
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
    CTFontRef font = mono_font(size, bold);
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

    /* compact panel in the style of a performance HUD: label left, value right, monospaced */
    float s = wh / 1100.0f; if (s < 1) s = 1;
    float fs = 11.5f * s, row = 16 * s, pad = 10 * s;
    float X = 14 * s, Y = 14 * s, W = 300 * s;
    float minv = 1e9f, maxv = 0;
    for (int i = 0; i < n; i++) { float v = hist[(pos - n + i + cap) % cap]; if (v < minv) minv = v; if (v > maxv) maxv = v; }
    if (!n) minv = 0;
    float fps = avg_ms > 0 ? 1000.0f / avg_ms : 0;
    char v[13][64];
    /* system, resolutions, load, then the frame numbers right above the graph */
    const char *lab[13] = {"Device", "OS", "Display", "Pipeline", "Game", "Render", "CPU", "GPU", "RAM", "Power", "FPS", "Frame", "Min/Max"};
    snprintf(v[0], 64, "%s", chip); snprintf(v[1], 64, "%s", os); snprintf(v[2], 64, "%s  %s", gpu, refresh);
    snprintf(v[3], 64, "%s", pipeline); snprintf(v[4], 64, "%d x %d", game_w, game_h); snprintf(v[5], 64, "%d x %d", fbo_w, fbo_h);
    snprintf(v[6], 64, "%.0f %%", stat_cpu < 0 ? 0 : stat_cpu); snprintf(v[7], 64, "%.0f %%", stat_gpu < 0 ? 0 : stat_gpu);
    if (stat_cpu_c > 0) snprintf(v[6] + strlen(v[6]), 64 - strlen(v[6]), "  %.0f \u00b0C", stat_cpu_c);
    if (stat_gpu_c > 0) snprintf(v[7] + strlen(v[7]), 64 - strlen(v[7]), "  %.0f \u00b0C", stat_gpu_c);
    snprintf(v[8], 64, "%.0f MB", stat_ram_mb < 0 ? 0 : stat_ram_mb);
    /* power: the game's own CPU energy, and the whole Mac (SMC sensor, or battery drain) */
    if (stat_sys_w >= 0) snprintf(v[9], 64, "game %.1f W  Mac %.1f W", stat_game_w < 0 ? 0 : stat_game_w, stat_sys_w);
    else snprintf(v[9], 64, "game %.1f W", stat_game_w < 0 ? 0 : stat_game_w);
    snprintf(v[10], 64, "%.0f", fps); snprintf(v[11], 64, "%.2f ms", avg_ms); snprintf(v[12], 64, "%.1f / %.1f ms", minv, maxv);
    float gh = 34 * s;
    float H = pad * 2 + row * 13 + 8 * s + gh + 4 * s;
    rounded(X, Y, W, H, 8 * s, 0.0f, 0.0f, 0.0f, 0.62f);
    float y = Y + pad;
    for (int i = 0; i < 13; i++) {
        bool hot = i == 10;
        text(X + pad, y, lab[i], fs, false, 0.62f, 0.64f, 0.68f, 1);
        float r = 1, g = 1, b = 1;
        if (i == 10) { if (fps >= 110) { r = 0.4f; g = 0.95f; b = 0.55f; } else if (fps >= 55) { r = 1; g = 0.85f; b = 0.3f; } else { r = 1; g = 0.4f; b = 0.35f; } }
        text(X + W - pad - text_w(v[i], fs, hot), y, v[i], fs, hot, r, g, b, 1);
        y += row;
        if (i == 3 || i == 5 || i == 9) {   /* thin separators between groups */
            rect(X + pad, y + 1 * s, W - 2 * pad, 1 * s, 1, 1, 1, 0.08f);
        }
    }
    y += 6 * s;
    /* frame-time line graph, 0..33 ms, guides at 120 and 60 Hz */
    float gx = X + pad, gw = W - 2 * pad, top = 33.3f;
    rect(gx, y, gw, gh, 1, 1, 1, 0.05f);
    const float guides[2] = {8.33f, 16.67f};
    for (int k = 0; k < 2; k++) {
        float ly = y + gh - gh * guides[k] / top;
        rect(gx, ly, gw, 1 * s, 1, 1, 1, 0.14f);
    }
    if (n > 1) {
        glEnable(GL_LINE_SMOOTH); glHint(GL_LINE_SMOOTH_HINT, GL_NICEST); glLineWidth(1.5f * s);
        glBegin(GL_LINE_STRIP);
        for (int i = 0; i < n; i++) {
            float fv = hist[(pos - n + i + cap) % cap]; if (fv > top) fv = top;
            frame_color(fv, 0.95f);
            glVertex2f(gx + gw * i / (cap - 1), y + gh - gh * fv / top);
        }
        glEnd();
        glDisable(GL_LINE_SMOOTH);
    }
    glMatrixMode(GL_TEXTURE); glPopMatrix();
    glMatrixMode(GL_PROJECTION); glPopMatrix();
    glMatrixMode(GL_MODELVIEW); glPopMatrix();
    glPopAttrib();
    glActiveTexture(GL_TEXTURE0);
}
