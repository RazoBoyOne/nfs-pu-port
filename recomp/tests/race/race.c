/* stress: the game's own stream producer (0x56be40) against its consumer (0x56c540), as two threads */
#include "cpu.h"
#include "functable.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/mman.h>
_Thread_local int64_t x87_box[64]; _Thread_local uint32_t x87_box_n, eflags_id;
/* used by gen.py CACHED functions */
uint64_t rt_now_ns(void) { return 0; }
void rt_cached_note(uint32_t fn, uint32_t v, uint64_t ns) { (void)fn; (void)v; (void)ns; }
const GuestFunc *GUEST_FUNCS; unsigned GUEST_FUNCS_COUNT;
static pthread_mutex_t cs;
static int serial;
void guest_abort(CPU *c, uint32_t e, const char *w) { printf("abort %#x %s\n", e, w); exit(2); }
void ret_mismatch(CPU *c, uint32_t e) { printf("ret mismatch %#x\n", e); exit(2); }
void rt_cpuid(CPU *c) {} void rt_rdtsc(CPU *c) {}
#define ENTER 0xfeed1000u
#define LEAVE 0xfeed2000u
void dispatch(CPU *c, uint32_t t) {
    if (t == ENTER || t == LEAVE) {
        if (t == ENTER) pthread_mutex_lock(&cs); else pthread_mutex_unlock(&cs);
        c->ret_to = rd32(c->r[ESP]); c->r[ESP] += 8; return;
    }
    if (t == 0xfeed3000u) { printf("game error handler called\n"); exit(3); }
    void (*f)(CPU *) = guest_func_lookup(t); if (!f) { printf("unknown %#x\n", t); exit(2); } f(c);
}
#define S 0x20000000u      /* stream object */
#define IDS 0x20001000u
#define RQ 0x20002000u
#define RING 0x20010000u
static uint32_t call(CPU *c, uint32_t f, uint32_t a) {
    uint32_t sp = c->r[ESP]; c->r[ESP] -= 4; wr32(c->r[ESP], a); c->r[ESP] -= 4; wr32(c->r[ESP], 0xbadc0deu);
    guest_func_lookup(f)(c); c->r[ESP] = sp; return c->r[EAX];
}
static _Atomic uint64_t produced, consumed, beat; static _Atomic int bad;
static int locked;
#define CS_ADDR 0x20003000u
static void *producer(void *p) {
    CPU c = {0}; c.r[ESP] = 0x30010000u; c.tagempty = 0xff; c.cw = 0x27f;
    uint32_t at = RING;
    for (uint64_t n = 0; n < (uint64_t)(uintptr_t)p; n++) {
        while (atomic_load(&produced) - atomic_load(&consumed) > 3) ;      /* a few chunks in flight, as in the ring */
        uint32_t size = 16 + 16 * (n % 5);
        if (at + size + 8 > RING + 0x8000) { wr32(at, 0xffffffffu); wr32(at + 4, 8); at = RING; }
        wr32(at, 0x11223344); wr32(at + 4, size);
        wr32(S + 0x44, at); wr32(S + 0x48, at + size);
        atomic_fetch_add(&produced, 1);
        call(&c, 0x56be40, S);
        at += size;
        for (volatile int k = 0; k < (int)(n % 60); k++) ;
    }
    return 0;
}
static void *consumer(void *p) {
    CPU c = {0}; c.r[ESP] = 0x30030000u; c.tagempty = 0xff; c.cw = 0x27f;
    uint32_t expect = RING; uint64_t n = 0;
    while (n < (uint64_t)(uintptr_t)p) {
        atomic_fetch_add(&beat, 1);
        if (locked) pthread_mutex_lock(&cs);
        uint32_t r = call(&c, 0x56c540, IDS);
        if (locked) pthread_mutex_unlock(&cs);
        if (!r) continue;
        uint32_t size = 16 + 16 * (n % 5);
        if (expect + size + 8 > RING + 0x8000) expect = RING;
        if (r != expect) { printf("WRONG CHUNK at %llu: got %#x expected %#x (count %d)\n", n, r, expect, (int)rd32(IDS + 8)); atomic_store(&bad, 1); return 0; }
        expect += size; n++; atomic_store(&consumed, n);
    }
    return 0;
}
int main(int ac, char **av) {
    uint64_t N = strtoull(av[1], 0, 10); locked = ac > 2 && atoi(av[2]);
    GUEST_FUNCS = GUEST_FUNCS_main; GUEST_FUNCS_COUNT = GUEST_FUNCS_main_COUNT;
    if (mmap((void *)MEM_FIXED, (1ull << 32) + 0x10000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0) != (void *)MEM_FIXED) return 9;
    pthread_mutexattr_t ma; pthread_mutexattr_init(&ma); pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&cs, &ma);
    wr32(0x5b2078, ENTER); wr32(0x5b206c, LEAVE); wr32(0x5debf0, 0xfeed3000u);
    wr32(S, 0x4d525453); wr32(S + 4, CS_ADDR); wr32(S + 0x18, IDS); wr32(S + 0x1c, 1); wr32(S + 0x20, RING);
    wr32(S + 0x34, 0x7fffffff); wr32(S + 0x44, RING); wr32(S + 0x48, RING); wr32(S + 0x50, RQ);
    wr32(RQ + 4, 2); wr32(RQ + 0x120, 0x7777);
    /* stream id record: object, id, count, current */
    wr32(IDS, S); wr32(IDS + 4, 1);
#include "filter.h"
    pthread_t a, b; pthread_create(&a, 0, producer, (void *)N); pthread_create(&b, 0, consumer, (void *)N);
    uint64_t last = ~0ull; int still = 0;
    for (;;) {
        usleep(100000);
        if (atomic_load(&bad)) { printf("RACE after %llu chunks\n", consumed); return 1; }
        if (consumed >= N) { printf("OK: %llu chunks\n", consumed); return 0; }
        uint64_t b = beat; still = b == last ? still + 1 : 0; last = b;
        if (still > 20) { printf("HANG inside 0x56c540 after %llu chunks: count %d, current %#x\n", consumed, (int)rd32(IDS + 8), rd32(IDS + 12)); return 1; }
    }
}
