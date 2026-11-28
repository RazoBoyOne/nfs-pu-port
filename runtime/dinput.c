/* DirectInput (DINPUT.dll, IDirectInputA / IDirectInputDeviceA/2A): keyboard and mouse. */
#include "rt.h"
#include "input.h"

#define K(name) static uint32_t name(CPU *c, const uint32_t *a)
#define DIERR_NOTACQUIRED 0x8007000cu
#define DIERR_DEVICENOTREG 0x80040154u
#define DI_BUFFEROVERFLOW 1u

enum { DEV_KEYBOARD, DEV_MOUSE };
typedef struct Dev { int kind; bool acquired; uint32_t buffer_size, seen; int last_dx, last_dy; } Dev;

static uint32_t vt_di, vt_dev;

/* ---- IDirectInputA ---- */
K(QI_di) { return E_NOINTERFACE; }
K(AddRef) { return 1; }
K(Release) { return 0; }
K(CreateDevice) {   /* (this, rguid, lplpDev, outer) */
    Dev *d = calloc(1, sizeof *d);
    /* GUID_SysKeyboard 6F1D2B61-..., GUID_SysMouse 6F1D2B60-... */
    if (rd32(a[1]) == 0x6f1d2b61u) d->kind = DEV_KEYBOARD;
    else if (rd32(a[1]) == 0x6f1d2b60u) d->kind = DEV_MOUSE;
    else { LOG("DirectInput CreateDevice: unknown device %08x", rd32(a[1])); free(d); return DIERR_DEVICENOTREG; }
    d->seen = keyev_count;
    wr32(a[2], com_new(vt_dev, d));
    TRACE("DirectInput CreateDevice %s", d->kind == DEV_KEYBOARD ? "keyboard" : "mouse");
    return COM_OK;
}
K(EnumDevices) {   /* (this, type, callback, ref, flags): game controllers are added later */
    TRACE("DirectInput EnumDevices type=%u", a[1]);
    return COM_OK;
}
K(GetDeviceStatus) { return 1; /* DI_NOTATTACHED */ }
K(Initialize_di) { return COM_OK; }

/* ---- IDirectInputDevice ---- */
static Dev *dev(uint32_t this) { return com_host(this); }
K(QI_dev) {
    /* IID_IDirectInputDevice2A 5944E682-C92E-11CF-BFC7-444553540000: same object (vtable has the 2A methods) */
    if (rd32(a[1]) == 0x5944e682u || rd32(a[1]) == 0x5944e680u) { wr32(a[2], a[0]); return COM_OK; }
    wr32(a[2], 0);
    return E_NOINTERFACE;
}
K(GetCapabilities) {
    uint32_t p = a[1];
    Dev *d = dev(a[0]);
    wr32(p + 4, 0x00000001);   /* DIDC_ATTACHED */
    wr32(p + 8, d->kind == DEV_KEYBOARD ? 0x13 : 0x12);
    wr32(p + 12, d->kind == DEV_KEYBOARD ? 0 : 3);
    wr32(p + 16, d->kind == DEV_KEYBOARD ? 128 : 4);
    wr32(p + 20, 0);
    return COM_OK;
}
K(EnumObjects) { return COM_OK; }
K(GetProperty) { return 0x80070057u; }
K(SetProperty) {   /* (this, rguidProp, header): DIPROP_BUFFERSIZE = 1 */
    if (a[1] == 1) dev(a[0])->buffer_size = rd32(a[2] + 16);
    return COM_OK;
}
K(Acquire) { Dev *d = dev(a[0]); if (!d->acquired) d->seen = keyev_count; d->acquired = true; return COM_OK; }
K(Unacquire) { dev(a[0])->acquired = false; return COM_OK; }
K(GetDeviceState) {   /* (this, cb, data) */
    Dev *d = dev(a[0]);
    if (!d->acquired) return DIERR_NOTACQUIRED;
    if (d->kind == DEV_KEYBOARD) {
        uint32_t n = a[1] < 256 ? a[1] : 256;
        for (uint32_t i = 0; i < n; i++) MEM[a[2] + i] = dik_down[i] ? 0x80 : 0;
    } else {
        int dx = __atomic_exchange_n(&mouse_dx, 0, __ATOMIC_RELAXED);
        int dy = __atomic_exchange_n(&mouse_dy, 0, __ATOMIC_RELAXED);
        int dz = __atomic_exchange_n(&mouse_dz, 0, __ATOMIC_RELAXED);
        memset(MEM + a[2], 0, a[1]);
        wr32(a[2], dx); wr32(a[2] + 4, dy); wr32(a[2] + 8, dz);
        for (int i = 0; i < 3 && 12 + i < (int)a[1]; i++) MEM[a[2] + 12 + i] = mouse_btn[i] ? 0x80 : 0;
    }
    return COM_OK;
}
K(GetDeviceData) {   /* (this, cbObjectData, rgdod, pdwInOut, flags) */
    Dev *d = dev(a[0]);
    if (!d->acquired) return DIERR_NOTACQUIRED;
    uint32_t want = rd32(a[3]), got = 0, rc = COM_OK;
    if (d->kind != DEV_KEYBOARD) { wr32(a[3], 0); return COM_OK; }
    uint32_t end = __atomic_load_n(&keyev_count, __ATOMIC_ACQUIRE);
    if (end - d->seen > KEYEV_N) { d->seen = end - KEYEV_N; rc = DI_BUFFEROVERFLOW; }
    uint32_t s = d->seen;
    while (s != end && (a[2] == 0 || got < want)) {
        KeyEv e = keyev[s % KEYEV_N];
        if (a[2]) {
            uint32_t o = a[2] + got * a[1];
            wr32(o, e.dik); wr32(o + 4, e.down ? 0x80 : 0); wr32(o + 8, e.time); wr32(o + 12, e.seq);
        }
        got++; s++;
    }
    if (!(a[4] & 1)) d->seen = s;   /* DIGDD_PEEK leaves the buffer */
    wr32(a[3], got);
    return rc;
}
K(SetDataFormat) { return COM_OK; }
K(SetEventNotification) { return COM_OK; }
K(SetCooperativeLevel) { return COM_OK; }
K(GetObjectInfo) { return 0x80070057u; }
K(GetDeviceInfo) {
    uint32_t p = a[1];
    Dev *d = dev(a[0]);
    uint32_t sz = rd32(p);
    memset(MEM + p + 4, 0, sz - 4);
    wr32(p + 36, d->kind == DEV_KEYBOARD ? 0x13 : 0x12);
    strcpy((char *)MEM + p + 40, d->kind == DEV_KEYBOARD ? "Keyboard" : "Mouse");
    strcpy((char *)MEM + p + 300, d->kind == DEV_KEYBOARD ? "Keyboard" : "Mouse");
    return COM_OK;
}
K(Poll) { return COM_OK; }
K(Initialize_dev) { return COM_OK; }

static const ComM DI[] = {
    {"QueryInterface", QI_di, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1}, {"CreateDevice", CreateDevice, 4},
    {"EnumDevices", EnumDevices, 5}, {"GetDeviceStatus", GetDeviceStatus, 2}, {"RunControlPanel", NULL, 3},
    {"Initialize", Initialize_di, 3},
};
static const ComM DEVM[] = {
    {"QueryInterface", QI_dev, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1},
    {"GetCapabilities", GetCapabilities, 2}, {"EnumObjects", EnumObjects, 4}, {"GetProperty", GetProperty, 3},
    {"SetProperty", SetProperty, 3}, {"Acquire", Acquire, 1}, {"Unacquire", Unacquire, 1},
    {"GetDeviceState", GetDeviceState, 3}, {"GetDeviceData", GetDeviceData, 5}, {"SetDataFormat", SetDataFormat, 2},
    {"SetEventNotification", SetEventNotification, 2}, {"SetCooperativeLevel", SetCooperativeLevel, 3},
    {"GetObjectInfo", GetObjectInfo, 4}, {"GetDeviceInfo", GetDeviceInfo, 2}, {"RunControlPanel", NULL, 3},
    {"Initialize", Initialize_dev, 4}, {"CreateEffect", NULL, 5}, {"EnumEffects", NULL, 4},
    {"GetEffectInfo", NULL, 3}, {"GetForceFeedbackState", NULL, 2}, {"SendForceFeedbackCommand", NULL, 2},
    {"EnumCreatedEffectObjects", NULL, 4}, {"Escape", NULL, 2}, {"Poll", Poll, 1}, {"SendDeviceData", NULL, 5},
};

K(DirectInputCreateA) {   /* (hinst, version, lplpDI, outer) */
    if (!vt_di) { vt_di = com_vtbl("IDirectInputA", DI, 8); vt_dev = com_vtbl("IDirectInputDevice2A", DEVM, 27); }
    TRACE("DirectInputCreateA version %#x", a[1]);
    wr32(a[2], com_new(vt_di, NULL));
    return COM_OK;
}
static const Import T[] = {{"dinput", "DirectInputCreateA", DirectInputCreateA, 4, false}};
void dinput_init(void) { register_imports(T, 1); }
