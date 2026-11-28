/* DirectSound (DSOUND.dll, by ordinal: #1 DirectSoundCreate, #6 DirectSoundEnumerateA). */
#include "rt.h"
#define K(name) static uint32_t name(CPU *c, const uint32_t *a)

K(DirectSoundCreate) { LOG("DirectSoundCreate: no sound yet"); return 0x88780078u; /* DSERR_NODRIVER */ }
K(DirectSoundEnumerateA) { return COM_OK; }
static const Import T[] = {
    {"dsound", "#1", DirectSoundCreate, 3, false},
    {"dsound", "#6", DirectSoundEnumerateA, 2, false},
};
void dsound_init(void) { register_imports(T, 2); }
