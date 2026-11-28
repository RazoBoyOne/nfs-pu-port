/* DirectDraw (DDRAW.dll): only what the game uses outside THRASH. Unlisted methods abort with their name. */
#include "rt.h"
#define K(name) static uint32_t name(CPU *c, const uint32_t *a)

static uint32_t vt_dd;
K(AddRef) { return 1; }
K(Release) { return 0; }
K(QI) { wr32(a[2], 0); return E_NOINTERFACE; }

static const ComM DD[] = {
    {"QueryInterface", QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1}, {"Compact", NULL, 1},
    {"CreateClipper", NULL, 4}, {"CreatePalette", NULL, 5}, {"CreateSurface", NULL, 4},
    {"DuplicateSurface", NULL, 3}, {"EnumDisplayModes", NULL, 5}, {"EnumSurfaces", NULL, 5},
    {"FlipToGDISurface", NULL, 1}, {"GetCaps", NULL, 3}, {"GetDisplayMode", NULL, 2}, {"GetFourCCCodes", NULL, 3},
    {"GetGDISurface", NULL, 2}, {"GetMonitorFrequency", NULL, 2}, {"GetScanLine", NULL, 2},
    {"GetVerticalBlankStatus", NULL, 2}, {"Initialize", NULL, 2}, {"RestoreDisplayMode", NULL, 1},
    {"SetCooperativeLevel", NULL, 3}, {"SetDisplayMode", NULL, 4}, {"WaitForVerticalBlank", NULL, 3},
};

K(DirectDrawEnumerateA) {   /* (callback, ctx): one display, the primary */
    uint32_t desc = host_strdup("Primary Display Driver"), name = host_strdup("display");
    uint32_t args[4] = {0, desc, name, a[1]};
    call_guest(c, a[0], 4, args);
    return COM_OK;
}
K(DirectDrawCreate) {   /* (guid, lplpDD, outer) */
    if (!vt_dd) vt_dd = com_vtbl("IDirectDraw", DD, 23);
    wr32(a[1], com_new(vt_dd, NULL));
    return COM_OK;
}
static const Import T[] = {
    {"ddraw", "DirectDrawEnumerateA", DirectDrawEnumerateA, 2, false},
    {"ddraw", "DirectDrawCreate", DirectDrawCreate, 3, false},
};
void ddraw_init(void) { register_imports(T, 2); }
