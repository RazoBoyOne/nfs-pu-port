/* Guest x86-32 CPU state and helpers used by recompiled code. */
#pragma once
#include <stdint.h>
#include <string.h>

enum { EAX, ECX, EDX, EBX, ESP, EBP, ESI, EDI };

/* Lazy flag operations: flags are computed on demand from the last op. */
enum {
    FOP_EXPLICIT, /* eflags bits stored directly in fexp */
    FOP_ADD, FOP_ADC, FOP_SUB, FOP_SBB, FOP_LOGIC, FOP_INC, FOP_DEC,
};

#define F_CF 0x001u
#define F_PF 0x004u
#define F_AF 0x010u
#define F_ZF 0x040u
#define F_SF 0x080u
#define F_DF 0x400u
#define F_OF 0x800u
#define F_ARITH (F_CF | F_PF | F_AF | F_ZF | F_SF | F_OF)

typedef struct CPU {
    uint32_t r[8];
    uint32_t fop, fres, fa, fb, fsz, fcf; /* lazy flags; fcf = carry in / preserved CF */
    uint32_t fexp;                        /* explicit arithmetic flags */
    uint32_t df;                          /* direction flag: 0 or 1 */
    uint32_t fs_base;                     /* TEB address */
    uint32_t eip_fault;                   /* guest address of the instruction that aborted */
} CPU;

extern uint8_t *MEM; /* base of the 4 GB guest address space */

void guest_abort(CPU *c, uint32_t eip, const char *why) __attribute__((noreturn));
void rt_cpuid(CPU *c);
void rt_rdtsc(CPU *c);

/* ---- memory ---- */
static inline uint8_t  rd8 (uint32_t a) { return MEM[a]; }
static inline uint16_t rd16(uint32_t a) { uint16_t v; memcpy(&v, MEM + a, 2); return v; }
static inline uint32_t rd32(uint32_t a) { uint32_t v; memcpy(&v, MEM + a, 4); return v; }
static inline uint64_t rd64(uint32_t a) { uint64_t v; memcpy(&v, MEM + a, 8); return v; }
static inline void wr8 (uint32_t a, uint8_t v)  { MEM[a] = v; }
static inline void wr16(uint32_t a, uint16_t v) { memcpy(MEM + a, &v, 2); }
static inline void wr32(uint32_t a, uint32_t v) { memcpy(MEM + a, &v, 4); }
static inline void wr64(uint32_t a, uint64_t v) { memcpy(MEM + a, &v, 8); }

/* ---- sub-registers ---- */
static inline uint8_t  get8 (CPU *c, int i) { return i < 4 ? (uint8_t)c->r[i] : (uint8_t)(c->r[i - 4] >> 8); }
static inline void     set8 (CPU *c, int i, uint8_t v) {
    if (i < 4) c->r[i] = (c->r[i] & 0xffffff00u) | v;
    else       c->r[i - 4] = (c->r[i - 4] & 0xffff00ffu) | ((uint32_t)v << 8);
}
static inline uint16_t get16(CPU *c, int i) { return (uint16_t)c->r[i]; }
static inline void     set16(CPU *c, int i, uint16_t v) { c->r[i] = (c->r[i] & 0xffff0000u) | v; }

/* ---- stack ---- */
static inline void push32(CPU *c, uint32_t v) { c->r[ESP] -= 4; wr32(c->r[ESP], v); }
static inline uint32_t pop32(CPU *c) { uint32_t v = rd32(c->r[ESP]); c->r[ESP] += 4; return v; }
static inline void push16(CPU *c, uint16_t v) { c->r[ESP] -= 2; wr16(c->r[ESP], v); }
static inline uint16_t pop16(CPU *c) { uint16_t v = rd16(c->r[ESP]); c->r[ESP] += 2; return v; }

/* ---- flags ---- */
static inline uint32_t szmask(uint32_t sz) { return sz == 32 ? 0xffffffffu : (1u << sz) - 1; }
static inline uint32_t szsign(uint32_t sz) { return 1u << (sz - 1); }

static inline void setf(CPU *c, uint32_t op, uint32_t sz, uint32_t res, uint32_t a, uint32_t b) {
    c->fop = op; c->fsz = sz; c->fres = res & szmask(sz); c->fa = a & szmask(sz); c->fb = b & szmask(sz);
}

static inline int flag_cf(CPU *c) {
    switch (c->fop) {
    case FOP_ADD:   return c->fres < c->fa;
    case FOP_ADC:   return c->fcf ? c->fres <= c->fa : c->fres < c->fa;
    case FOP_SUB:   return c->fa < c->fb;
    case FOP_SBB:   return c->fcf ? c->fa <= c->fb : c->fa < c->fb;
    case FOP_LOGIC: return 0;
    case FOP_INC: case FOP_DEC: return c->fcf;
    default:        return (c->fexp & F_CF) != 0;
    }
}
static inline int flag_zf(CPU *c) { return c->fop == FOP_EXPLICIT ? (c->fexp & F_ZF) != 0 : c->fres == 0; }
static inline int flag_sf(CPU *c) { return c->fop == FOP_EXPLICIT ? (c->fexp & F_SF) != 0 : (c->fres & szsign(c->fsz)) != 0; }
static inline int flag_pf(CPU *c) {
    if (c->fop == FOP_EXPLICIT) return (c->fexp & F_PF) != 0;
    return !__builtin_parity(c->fres & 0xff);
}
static inline int flag_of(CPU *c) {
    uint32_t s = c->fop == FOP_EXPLICIT ? 0 : szsign(c->fsz);
    switch (c->fop) {
    case FOP_ADD: case FOP_ADC: return (((c->fa ^ c->fres) & (c->fb ^ c->fres)) & s) != 0;
    case FOP_SUB: case FOP_SBB: return (((c->fa ^ c->fb) & (c->fa ^ c->fres)) & s) != 0;
    case FOP_LOGIC: return 0;
    case FOP_INC: return c->fres == s;
    case FOP_DEC: return c->fres == s - 1;
    default:      return (c->fexp & F_OF) != 0;
    }
}
static inline int flag_af(CPU *c) {
    switch (c->fop) {
    case FOP_ADD: case FOP_ADC: case FOP_SUB: case FOP_SBB: return ((c->fa ^ c->fb ^ c->fres) & 0x10) != 0;
    case FOP_INC: return (c->fres & 0xf) == 0;
    case FOP_DEC: return (c->fres & 0xf) == 0xf;
    case FOP_LOGIC: return 0;
    default: return (c->fexp & F_AF) != 0;
    }
}
static inline uint32_t get_flags(CPU *c) {
    return (flag_cf(c) ? F_CF : 0) | (flag_pf(c) ? F_PF : 0) | (flag_af(c) ? F_AF : 0) |
           (flag_zf(c) ? F_ZF : 0) | (flag_sf(c) ? F_SF : 0) | (flag_of(c) ? F_OF : 0);
}
static inline void set_flags_explicit(CPU *c, uint32_t f) { c->fop = FOP_EXPLICIT; c->fexp = f & F_ARITH; }
/* Build explicit flags from a result plus given CF/OF/AF (shifts, mul, ...). */
static inline void setf_szp(CPU *c, uint32_t sz, uint32_t res, int cf, int of, int af) {
    res &= szmask(sz);
    set_flags_explicit(c, (cf ? F_CF : 0) | (of ? F_OF : 0) | (af ? F_AF : 0) | (res == 0 ? F_ZF : 0) |
                          ((res & szsign(sz)) ? F_SF : 0) | (!__builtin_parity(res & 0xff) ? F_PF : 0));
}
/* eflags image for pushfd: bit 1 always set, IF set */
static inline uint32_t get_eflags(CPU *c) { return get_flags(c) | 0x202u | (c->df ? F_DF : 0); }
static inline void set_eflags(CPU *c, uint32_t f) { set_flags_explicit(c, f); c->df = (f & F_DF) != 0; }

/* x86 condition codes 0..15 (o no b ae e ne be a s ns p np l ge le g) */
static inline int cond(CPU *c, int cc) {
    int r;
    switch (cc >> 1) {
    case 0: r = flag_of(c); break;
    case 1: r = flag_cf(c); break;
    case 2: r = flag_zf(c); break;
    case 3: r = flag_cf(c) || flag_zf(c); break;
    case 4: r = flag_sf(c); break;
    case 5: r = flag_pf(c); break;
    case 6: r = flag_sf(c) != flag_of(c); break;
    default: r = flag_zf(c) || (flag_sf(c) != flag_of(c)); break;
    }
    return (cc & 1) ? !r : r;
}
