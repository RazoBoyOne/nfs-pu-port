/* USER32 replacement: one SDL window per guest window, a message queue, keyboard/mouse state.
   SDL video and events live on the host main thread; guest threads post requests to it. */
#include "rt.h"
#include "input.h"
#include <pthread.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>

#define K(name) static uint32_t name(CPU *c, const uint32_t *a)

volatile uint8_t vk_down[256], dik_down[256];
volatile int mouse_x, mouse_y, mouse_dx, mouse_dy, mouse_dz;
volatile uint8_t mouse_btn[3];
KeyEv keyev[KEYEV_N];
volatile uint32_t keyev_count;
void keyev_push(uint8_t dik, bool down) {
    uint32_t n = keyev_count;
    keyev[n % KEYEV_N] = (KeyEv){dik, down, (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000), n + 1};
    __atomic_store_n(&keyev_count, n + 1, __ATOMIC_RELEASE);
}

enum { WM_CREATE = 1, WM_DESTROY = 2, WM_SIZE = 5, WM_ACTIVATE = 6, WM_SETFOCUS = 7, WM_KILLFOCUS = 8, WM_PAINT = 0xf,
       WM_CLOSE = 0x10, WM_QUIT = 0x12, WM_SHOWWINDOW = 0x18, WM_ACTIVATEAPP = 0x1c, WM_SETCURSOR = 0x20,
       WM_NCCREATE = 0x81, WM_KEYDOWN = 0x100, WM_KEYUP = 0x101, WM_CHAR = 0x102, WM_SYSKEYDOWN = 0x104,
       WM_SYSKEYUP = 0x105, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201, WM_LBUTTONUP = 0x202,
       WM_RBUTTONDOWN = 0x204, WM_RBUTTONUP = 0x205 };

/* ---------------- windows ---------------- */
typedef struct Win { uint32_t hwnd, wndproc, style, exstyle, x, y, w, h, tid; SDL_Window *sdl; char title[128]; } Win;
static Win wins[16];
static int nwins;
#define HWND_DESKTOP 0x10010u
static Win *win_get(uint32_t h) {
    for (int i = 0; i < nwins; i++) if (wins[i].hwnd == h) return &wins[i];
    return NULL;
}
SDL_Window *main_sdl_window(void) { return nwins ? wins[0].sdl : NULL; }
void main_window_size(int *w, int *h) { *w = nwins ? wins[0].w : 640; *h = nwins ? wins[0].h : 480; }

typedef struct Cls { char name[64]; uint32_t wndproc; } Cls;
static Cls classes[32];
static int ncls;

/* ---------------- message queue (all guest windows) ---------------- */
typedef struct Msg { uint32_t hwnd, msg, w, l, time, x, y; } Msg;
#define QN 4096
static Msg q[QN];
static unsigned qh, qt;
static pthread_mutex_t ql = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t qc = PTHREAD_COND_INITIALIZER;
static uint64_t t0;
static uint32_t ms_now(void) { return (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000); }

static void post(uint32_t hwnd, uint32_t msg, uint32_t w, uint32_t l) {
    pthread_mutex_lock(&ql);
    if (qt - qh < QN) q[qt++ % QN] = (Msg){hwnd, msg, w, l, ms_now(), mouse_x, mouse_y};
    pthread_cond_broadcast(&qc);
    pthread_mutex_unlock(&ql);
}
static uint32_t call_wndproc(CPU *c, Win *w, uint32_t msg, uint32_t wp, uint32_t lp) {
    if (!w || !w->wndproc) return 0;
    uint32_t args[4] = {w->hwnd, msg, wp, lp};
    return call_guest(c, w->wndproc, 4, args);
}

/* ---------------- host main thread ---------------- */
static void run_on_main(void (*f)(void *), void *p) {
    if (!SDL_RunOnMainThread(f, p, true)) fatal("SDL_RunOnMainThread: %s", SDL_GetError());
}
typedef struct WinReq { Win *w; } WinReq;
static void main_create_window(void *p) {
    Win *w = ((WinReq *)p)->w;
    int sw = w->w * 2, sh = w->h * 2;
    w->sdl = SDL_CreateWindow(w->title, sw, sh, SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE | SDL_WINDOW_METAL);
    if (!w->sdl) fatal("SDL_CreateWindow: %s", SDL_GetError());
}
static void main_resize_window(void *p) {
    Win *w = ((WinReq *)p)->w;
    if (w->sdl) SDL_SetWindowSize(w->sdl, w->w * 2, w->h * 2);
}
static void main_show(void *p) {
    Win *w = ((WinReq *)p)->w;
    if (w->sdl) { SDL_ShowWindow(w->sdl); SDL_RaiseWindow(w->sdl); }
}
static void main_cursor(void *p) { if (*(int *)p) SDL_ShowCursor(); else SDL_HideCursor(); }

void host_video_init(void) {
    t0 = ms_now();
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) fatal("SDL_Init: %s", SDL_GetError());
}

static void key_event(SDL_KeyboardEvent *e, bool down) {
    KeyMap m = key_map(e->scancode);
    if (m.vk) vk_down[m.vk] = down;
    if (m.dik && dik_down[m.dik] != down) keyev_push(m.dik, down);
    if (m.dik) dik_down[m.dik] = down;
    if (!nwins || !m.vk) return;
    uint32_t l = 1 | ((uint32_t)(m.dik & 0x7f) << 16) | ((m.dik & 0x80) ? 1u << 24 : 0) | (down ? (e->repeat ? 1u << 30 : 0) : 3u << 30);
    bool alt = vk_down[0x12];
    post(wins[0].hwnd, down ? (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) : (alt ? WM_SYSKEYUP : WM_KEYUP), m.vk, l);
}
static void mouse_pos(float x, float y) {
    if (!nwins || !wins[0].sdl) return;
    int ww, wh; SDL_GetWindowSize(wins[0].sdl, &ww, &wh);
    mouse_x = (int)(x * wins[0].w / (ww ? ww : 1));
    mouse_y = (int)(y * wins[0].h / (wh ? wh : 1));
}

void host_event_loop(void) {
    for (;;) {
        SDL_Event e;
        if (!SDL_WaitEventTimeout(&e, 5)) continue;
        do {
            switch (e.type) {
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (nwins) post(wins[0].hwnd, WM_CLOSE, 0, 0); else exit(0);
                break;
            case SDL_EVENT_KEY_DOWN: key_event(&e.key, true); break;
            case SDL_EVENT_KEY_UP: key_event(&e.key, false); break;
            case SDL_EVENT_TEXT_INPUT:
                for (const unsigned char *s = (const unsigned char *)e.text.text; *s; s++)
                    if (*s < 128 && nwins) post(wins[0].hwnd, WM_CHAR, *s, 1);
                break;
            case SDL_EVENT_MOUSE_MOTION:
                mouse_pos(e.motion.x, e.motion.y);
                mouse_dx += (int)e.motion.xrel; mouse_dy += (int)e.motion.yrel;
                if (nwins) post(wins[0].hwnd, WM_MOUSEMOVE, 0, (mouse_y << 16) | (mouse_x & 0xffff));
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
            case SDL_EVENT_MOUSE_BUTTON_UP: {
                bool d = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                int b = e.button.button == SDL_BUTTON_LEFT ? 0 : e.button.button == SDL_BUTTON_RIGHT ? 1 : 2;
                mouse_btn[b] = d;
                vk_down[b == 0 ? 1 : b == 1 ? 2 : 4] = d;
                mouse_pos(e.button.x, e.button.y);
                if (nwins && b < 2)
                    post(wins[0].hwnd, b == 0 ? (d ? WM_LBUTTONDOWN : WM_LBUTTONUP) : (d ? WM_RBUTTONDOWN : WM_RBUTTONUP),
                         0, (mouse_y << 16) | (mouse_x & 0xffff));
                break;
            }
            case SDL_EVENT_MOUSE_WHEEL: mouse_dz += (int)(e.wheel.y * 120); break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED:
                if (nwins) { post(wins[0].hwnd, WM_ACTIVATEAPP, 1, 0); post(wins[0].hwnd, WM_ACTIVATE, 1, 0); }
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST:
                memset((void *)vk_down, 0, sizeof vk_down); memset((void *)dik_down, 0, sizeof dik_down);
                break;
            }
        } while (SDL_PollEvent(&e));
    }
}

/* ---------------- API ---------------- */
K(RegisterClassA) {
    uint32_t p = a[0];
    if (ncls == 32) return 0;
    snprintf(classes[ncls].name, 64, "%s", rd32(p + 36) < 0x10000 ? "#atom" : gstr(rd32(p + 36)));
    classes[ncls].wndproc = rd32(p + 4);
    TRACE("RegisterClassA %s wndproc=%#x", classes[ncls].name, classes[ncls].wndproc);
    return 0xc000 + ncls++;
}
K(UnregisterClassA) { return 1; }
K(CreateWindowExA) {   /* (ex, class, title, style, x, y, w, h, parent, menu, inst, param) */
    const char *cn = a[1] < 0x10000 ? NULL : gstr(a[1]);
    uint32_t proc = 0;
    for (int i = 0; i < ncls; i++)
        if ((cn && !strcasecmp(classes[i].name, cn)) || (!cn && a[1] == 0xc000u + i)) proc = classes[i].wndproc;
    if (nwins == 16) return 0;
    Win *w = &wins[nwins];
    *w = (Win){0x10020u + 4 * nwins, proc, a[3], a[0], a[4], a[5], a[6], a[7], cur_tid(c), NULL, ""};
    if ((int)w->w <= 0 || (int)w->w > 4096) w->w = 640;
    if ((int)w->h <= 0 || (int)w->h > 4096) w->h = 480;
    snprintf(w->title, sizeof w->title, "%s", a[2] ? gstr(a[2]) : "Need for Speed Porsche");
    nwins++;
    WinReq r = {w}; run_on_main(main_create_window, &r);
    LOG("CreateWindowExA %s '%s' %ux%u style=%#x", cn ?: "?", w->title, w->w, w->h, a[3]);
    uint32_t cs = host_alloc(48);
    wr32(cs, a[11]); wr32(cs + 4, a[10]); wr32(cs + 8, a[9]); wr32(cs + 12, a[8]);
    wr32(cs + 16, w->h); wr32(cs + 20, w->w); wr32(cs + 24, w->y); wr32(cs + 28, w->x);
    wr32(cs + 32, w->style); wr32(cs + 36, a[2]); wr32(cs + 40, a[1]); wr32(cs + 44, w->exstyle);
    call_wndproc(c, w, WM_NCCREATE, 0, cs);
    if (call_wndproc(c, w, WM_CREATE, 0, cs) == 0xffffffffu) return 0;
    if (w->style & 0x10000000) {   /* WS_VISIBLE */
        run_on_main(main_show, &r);
        call_wndproc(c, w, WM_SHOWWINDOW, 1, 0);
        post(w->hwnd, WM_ACTIVATEAPP, 1, 0); post(w->hwnd, WM_ACTIVATE, 1, 0); post(w->hwnd, WM_SETFOCUS, 0, 0);
    }
    return w->hwnd;
}
K(DestroyWindow) {
    Win *w = win_get(a[0]);
    if (!w) return 0;
    call_wndproc(c, w, WM_DESTROY, 0, 0);
    return 1;
}
K(ShowWindow) {
    Win *w = win_get(a[0]);
    if (!w) return 0;
    bool was = w->style & 0x10000000;
    if (a[1]) {
        w->style |= 0x10000000;
        WinReq r = {w}; run_on_main(main_show, &r);
        if (!was) {
            call_wndproc(c, w, WM_SHOWWINDOW, 1, 0);
            post(w->hwnd, WM_ACTIVATEAPP, 1, 0); post(w->hwnd, WM_ACTIVATE, 1, 0); post(w->hwnd, WM_SETFOCUS, 0, 0);
        }
    }
    return was;
}
K(SetWindowPos) {   /* (hwnd, after, x, y, w, h, flags) */
    Win *w = win_get(a[0]);
    if (!w) return 0;
    if (!(a[6] & 1) && (int)a[4] > 0 && (int)a[5] > 0 && (a[4] != w->w || a[5] != w->h)) {   /* !SWP_NOSIZE */
        w->w = a[4]; w->h = a[5];
        WinReq r = {w}; run_on_main(main_resize_window, &r);
        TRACE("SetWindowPos %ux%u", w->w, w->h);
    }
    if (a[6] & 0x40) { WinReq r = {w}; run_on_main(main_show, &r); w->style |= 0x10000000; }   /* SWP_SHOWWINDOW */
    return 1;
}
K(GetWindowLongA) {
    Win *w = win_get(a[0]);
    if (!w) return 0;
    switch ((int32_t)a[1]) {
    case -4: return w->wndproc;
    case -16: return w->style;
    case -20: return w->exstyle;
    case -6: return IMAGE_BASE;
    default: return 0;
    }
}
K(GetClientRect) {
    Win *w = win_get(a[0]);
    int ww = w ? w->w : 640, hh = w ? w->h : 480;
    wr32(a[1], 0); wr32(a[1] + 4, 0); wr32(a[1] + 8, ww); wr32(a[1] + 12, hh);
    return 1;
}
K(AdjustWindowRect) { return 1; }
K(AdjustWindowRectEx) { return 1; }
K(GetDesktopWindow) { return HWND_DESKTOP; }
K(GetForegroundWindow) { return nwins ? wins[0].hwnd : 0; }
K(SetForegroundWindow) { return 1; }
K(SetActiveWindow) { return nwins ? wins[0].hwnd : 0; }
K(FindWindowA) { return 0; }
K(IsIconic) { return 0; }
K(GetWindowDC) { return 0x20000; }
K(ReleaseDC) { return 1; }
K(BeginPaint) { memset(MEM + a[1], 0, 64); wr32(a[1], 0x20000); return 0x20000; }
K(EndPaint) { return 1; }
K(GetSystemMetrics) {
    switch (a[0]) {
    case 0: return 640;   /* SM_CXSCREEN: the game's own mode is what matters */
    case 1: return 480;
    case 19: return 1;    /* SM_MOUSEPRESENT */
    default: return 0;
    }
}
K(SystemParametersInfoA) { if (a[2] && a[0] != 0x61) wr32(a[2], 0); return 1; }
K(LoadIconA) { return 0x30001; }
K(LoadCursorA) { return 0x30002; }
K(SetCursor) { return 0x30002; }
static int cursor_count;
K(ShowCursor) {
    int v = a[0] ? ++cursor_count : --cursor_count;
    int show = v >= 0;
    run_on_main(main_cursor, &show);
    return v;
}
K(GetCursorPos) { wr32(a[0], mouse_x); wr32(a[0] + 4, mouse_y); return 1; }
K(SetCursorPos) { return 1; }
K(ScreenToClient) { return 1; }
K(ClientToScreen) { return 1; }
K(GetKeyState) { return vk_down[a[0] & 255] ? 0xff80 : 0; }
K(GetAsyncKeyState) { return vk_down[a[0] & 255] ? 0x8000 : 0; }
K(keybd_event) { return 0; }
K(GetKeyboardType) { return a[0] == 0 ? 4 : a[0] == 2 ? 12 : 0; }
K(CharUpperA) {
    if (a[0] < 0x10000) return toupper(a[0] & 255);
    for (char *s = gstr(a[0]); *s; s++) *s = toupper((unsigned char)*s);
    return a[0];
}
K(MessageBoxA) { LOG("MessageBox [%s]: %s", gstr(a[2]) ?: "", gstr(a[1]) ?: ""); return 1; }
K(SetWindowsHookExA) { return 0x40001; }
K(UnhookWindowsHookEx) { return 1; }
K(CallNextHookEx) { return 0; }

K(GetMessageA) {   /* (msg, hwnd, min, max) */
    pthread_mutex_lock(&ql);
    while (qh == qt) pthread_cond_wait(&qc, &ql);
    Msg m = q[qh++ % QN];
    pthread_mutex_unlock(&ql);
    uint32_t p = a[0];
    wr32(p, m.hwnd); wr32(p + 4, m.msg); wr32(p + 8, m.w); wr32(p + 12, m.l);
    wr32(p + 16, m.time); wr32(p + 20, m.x); wr32(p + 24, m.y);
    return m.msg != WM_QUIT;
}
K(TranslateMessage) { return 0; }   /* WM_CHAR comes from SDL text input */
K(DispatchMessageA) {
    uint32_t p = a[0];
    Win *w = win_get(rd32(p));
    return call_wndproc(c, w, rd32(p + 4), rd32(p + 8), rd32(p + 12));
}
K(DefWindowProcA) {
    if (a[1] == WM_CLOSE) { Win *w = win_get(a[0]); if (w) call_wndproc(c, w, WM_DESTROY, 0, 0); }
    if (a[1] == WM_NCCREATE) return 1;
    return 0;
}
K(PostMessageA) { post(a[0], a[1], a[2], a[3]); return 1; }
K(PostThreadMessageA) { post(0, a[1], a[2], a[3]); return 1; }
K(SendNotifyMessageA) { post(a[0], a[1], a[2], a[3]); return 1; }
K(PostQuitMessage) { post(0, WM_QUIT, a[0], 0); return 0; }

/* wsprintfA(buf, fmt, ...): Windows printf subset, varargs read from the guest stack */
K(wsprintfA) {
    char *out = gstr(a[0]); const char *f = gstr(a[1]);
    int ai = 2, n = 0;
    while (*f && n < 1023) {
        if (*f != '%') { out[n++] = *f++; continue; }
        char spec[32]; int k = 0;
        spec[k++] = *f++;
        while (*f && strchr("-+ #0", *f) && k < 20) spec[k++] = *f++;
        while (*f && isdigit((unsigned char)*f) && k < 24) spec[k++] = *f++;
        if (*f == '.') { spec[k++] = *f++; while (*f && isdigit((unsigned char)*f) && k < 28) spec[k++] = *f++; }
        if (*f == 'l' || *f == 'h') f++;
        char conv = *f ? *f++ : 0;
        char tmp[512];
        if (conv == '%') { out[n++] = '%'; continue; }
        if (conv == 's' || conv == 'S') { spec[k++] = 's'; spec[k] = 0; uint32_t p = a[ai++]; snprintf(tmp, sizeof tmp, spec, p ? gstr(p) : "(null)"); }
        else if (conv == 'c') { spec[k++] = 'c'; spec[k] = 0; snprintf(tmp, sizeof tmp, spec, (int)(a[ai++] & 255)); }
        else if (conv == 'd' || conv == 'i') { spec[k++] = 'd'; spec[k] = 0; snprintf(tmp, sizeof tmp, spec, (int32_t)a[ai++]); }
        else if (conv == 'u' || conv == 'x' || conv == 'X') { spec[k++] = conv; spec[k] = 0; snprintf(tmp, sizeof tmp, spec, a[ai++]); }
        else { tmp[0] = 0; }
        for (char *t = tmp; *t && n < 1023; t++) out[n++] = *t;
    }
    out[n] = 0;
    return n;
}

#define S(n, k) {"user32", #n, n, k, false}
static const Import T[] = {
    S(RegisterClassA, 1), S(UnregisterClassA, 2), S(CreateWindowExA, 12), S(DestroyWindow, 1), S(ShowWindow, 2),
    S(SetWindowPos, 7), S(GetWindowLongA, 2), S(GetClientRect, 2), S(AdjustWindowRect, 3), S(AdjustWindowRectEx, 4),
    S(GetDesktopWindow, 0), S(GetForegroundWindow, 0), S(SetForegroundWindow, 1), S(SetActiveWindow, 1),
    S(FindWindowA, 2), S(IsIconic, 1), S(GetWindowDC, 1), S(ReleaseDC, 2), S(BeginPaint, 2), S(EndPaint, 2),
    S(GetSystemMetrics, 1), S(SystemParametersInfoA, 4), S(LoadIconA, 2), S(LoadCursorA, 2), S(SetCursor, 1),
    S(ShowCursor, 1), S(GetCursorPos, 1), S(SetCursorPos, 2), S(ScreenToClient, 2), S(ClientToScreen, 2),
    S(GetKeyState, 1), S(GetAsyncKeyState, 1), S(keybd_event, 4), S(GetKeyboardType, 1), S(CharUpperA, 1),
    S(MessageBoxA, 4), S(SetWindowsHookExA, 4), S(UnhookWindowsHookEx, 1), S(CallNextHookEx, 4),
    S(GetMessageA, 4), S(TranslateMessage, 1), S(DispatchMessageA, 1), S(DefWindowProcA, 4), S(PostMessageA, 4),
    S(PostThreadMessageA, 4), S(SendNotifyMessageA, 4), S(PostQuitMessage, 1),
    {"user32", "wsprintfA", wsprintfA, 2, true},
};
void user32_init(void) { register_imports(T, sizeof T / sizeof T[0]); }

/* ---------------- SDL scancode -> (VK, DIK) ---------------- */
KeyMap key_map(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) {
        static const uint8_t dik[26] = {0x1e,0x30,0x2e,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
                                        0x31,0x18,0x19,0x10,0x13,0x1f,0x14,0x16,0x2f,0x11,0x2d,0x15,0x2c};
        return (KeyMap){'A' + (s - SDL_SCANCODE_A), dik[s - SDL_SCANCODE_A]};
    }
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return (KeyMap){'1' + (s - SDL_SCANCODE_1), 2 + (s - SDL_SCANCODE_1)};
    if (s == SDL_SCANCODE_0) return (KeyMap){'0', 0x0b};
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F10) return (KeyMap){0x70 + (s - SDL_SCANCODE_F1), 0x3b + (s - SDL_SCANCODE_F1)};
    switch (s) {
    case SDL_SCANCODE_F11: return (KeyMap){0x7a, 0x57};
    case SDL_SCANCODE_F12: return (KeyMap){0x7b, 0x58};
    case SDL_SCANCODE_RETURN: return (KeyMap){0x0d, 0x1c};
    case SDL_SCANCODE_ESCAPE: return (KeyMap){0x1b, 0x01};
    case SDL_SCANCODE_BACKSPACE: return (KeyMap){0x08, 0x0e};
    case SDL_SCANCODE_TAB: return (KeyMap){0x09, 0x0f};
    case SDL_SCANCODE_SPACE: return (KeyMap){0x20, 0x39};
    case SDL_SCANCODE_MINUS: return (KeyMap){0xbd, 0x0c};
    case SDL_SCANCODE_EQUALS: return (KeyMap){0xbb, 0x0d};
    case SDL_SCANCODE_LEFTBRACKET: return (KeyMap){0xdb, 0x1a};
    case SDL_SCANCODE_RIGHTBRACKET: return (KeyMap){0xdd, 0x1b};
    case SDL_SCANCODE_BACKSLASH: return (KeyMap){0xdc, 0x2b};
    case SDL_SCANCODE_SEMICOLON: return (KeyMap){0xba, 0x27};
    case SDL_SCANCODE_APOSTROPHE: return (KeyMap){0xde, 0x28};
    case SDL_SCANCODE_GRAVE: return (KeyMap){0xc0, 0x29};
    case SDL_SCANCODE_COMMA: return (KeyMap){0xbc, 0x33};
    case SDL_SCANCODE_PERIOD: return (KeyMap){0xbe, 0x34};
    case SDL_SCANCODE_SLASH: return (KeyMap){0xbf, 0x35};
    case SDL_SCANCODE_CAPSLOCK: return (KeyMap){0x14, 0x3a};
    case SDL_SCANCODE_LSHIFT: return (KeyMap){0x10, 0x2a};
    case SDL_SCANCODE_RSHIFT: return (KeyMap){0x10, 0x36};
    case SDL_SCANCODE_LCTRL: return (KeyMap){0x11, 0x1d};
    case SDL_SCANCODE_RCTRL: return (KeyMap){0x11, 0x9d};
    case SDL_SCANCODE_LALT: return (KeyMap){0x12, 0x38};
    case SDL_SCANCODE_RALT: return (KeyMap){0x12, 0xb8};
    case SDL_SCANCODE_UP: return (KeyMap){0x26, 0xc8};
    case SDL_SCANCODE_DOWN: return (KeyMap){0x28, 0xd0};
    case SDL_SCANCODE_LEFT: return (KeyMap){0x25, 0xcb};
    case SDL_SCANCODE_RIGHT: return (KeyMap){0x27, 0xcd};
    case SDL_SCANCODE_INSERT: return (KeyMap){0x2d, 0xd2};
    case SDL_SCANCODE_DELETE: return (KeyMap){0x2e, 0xd3};
    case SDL_SCANCODE_HOME: return (KeyMap){0x24, 0xc7};
    case SDL_SCANCODE_END: return (KeyMap){0x23, 0xcf};
    case SDL_SCANCODE_PAGEUP: return (KeyMap){0x21, 0xc9};
    case SDL_SCANCODE_PAGEDOWN: return (KeyMap){0x22, 0xd1};
    case SDL_SCANCODE_PAUSE: return (KeyMap){0x13, 0xc5};
    case SDL_SCANCODE_KP_ENTER: return (KeyMap){0x0d, 0x9c};
    case SDL_SCANCODE_KP_PLUS: return (KeyMap){0x6b, 0x4e};
    case SDL_SCANCODE_KP_MINUS: return (KeyMap){0x6d, 0x4a};
    case SDL_SCANCODE_KP_MULTIPLY: return (KeyMap){0x6a, 0x37};
    case SDL_SCANCODE_KP_DIVIDE: return (KeyMap){0x6f, 0xb5};
    case SDL_SCANCODE_KP_0: return (KeyMap){0x60, 0x52};
    case SDL_SCANCODE_KP_1: return (KeyMap){0x61, 0x4f};
    case SDL_SCANCODE_KP_2: return (KeyMap){0x62, 0x50};
    case SDL_SCANCODE_KP_3: return (KeyMap){0x63, 0x51};
    case SDL_SCANCODE_KP_4: return (KeyMap){0x64, 0x4b};
    case SDL_SCANCODE_KP_5: return (KeyMap){0x65, 0x4c};
    case SDL_SCANCODE_KP_6: return (KeyMap){0x66, 0x4d};
    case SDL_SCANCODE_KP_7: return (KeyMap){0x67, 0x47};
    case SDL_SCANCODE_KP_8: return (KeyMap){0x68, 0x48};
    case SDL_SCANCODE_KP_9: return (KeyMap){0x69, 0x49};
    case SDL_SCANCODE_KP_PERIOD: return (KeyMap){0x6e, 0x53};
    default: return (KeyMap){0, 0};
    }
}
