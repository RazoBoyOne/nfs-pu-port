/* Coverage build (debug): which guest functions run in each window of frames.
   tools/cov/build.sh makes build/nfspu_cov; NFS_COV=<dir> writes <dir>/cov_<frame>.txt every
   NFS_COV_EVERY (60) frames, listing the functions entered since the previous file. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#define CAP (1 << 20)
static uint32_t set[CAP], cnt[CAP];   /* function address, calls in this window */
static uint64_t t_last;
static int on = -1;
static const char *dir;
static int every = 60;
/* NFS_COV_PROF=1: a sampler thread notes 10000 times a second which guest function was entered last;
   for every frame longer than 150 ms the 30 most sampled ones go to <dir>/prof_<frame>.txt */
static volatile uint32_t last_fn;
static _Thread_local int draw_thread;   /* set by cov_frame: only the drawing thread is sampled */
static uint32_t ps_fn[4096], ps_n[4096];
#include <pthread.h>
#include <unistd.h>
static void *sampler(void *p) {
    for (;;) {
        usleep(100);
        uint32_t f = last_fn, h = (f * 2654435761u) >> 20;
        for (int k = 0; k < 4096; k++, h = (h + 1) & 4095) {
            if (ps_fn[h] == f) { ps_n[h]++; break; }
            if (!ps_fn[h]) { ps_fn[h] = f; ps_n[h] = 1; break; }
        }
    }
    return 0;
}
static int prof = -1;
void cov_hit(uint32_t a) {
    if (draw_thread) last_fn = a;
    if (on < 0) { dir = getenv("NFS_COV"); on = dir != NULL; const char *e = getenv("NFS_COV_EVERY"); if (e) every = atoi(e); if (every < 1) every = 60; }
    if (!on) return;
    uint32_t h = (a * 2654435761u) >> 12;
    for (;; h = (h + 1) & (CAP - 1)) {
        uint32_t v = __atomic_load_n(&set[h], __ATOMIC_RELAXED);
        if (v == a) { __atomic_fetch_add(&cnt[h], 1, __ATOMIC_RELAXED); return; }
        if (v == 0) { if (__atomic_compare_exchange_n(&set[h], &v, a, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED) || v == a) { __atomic_fetch_add(&cnt[h], 1, __ATOMIC_RELAXED); return; } }
    }
}
void cov_frame(int n) {
    draw_thread = 1;
    if (prof < 0) { prof = getenv("NFS_COV_PROF") != NULL && getenv("NFS_COV"); if (prof) { pthread_t t; pthread_create(&t, 0, sampler, 0); } }
    if (prof > 0) {
        static uint64_t pt; struct timespec q; clock_gettime(CLOCK_MONOTONIC, &q);
        uint64_t now = (uint64_t)q.tv_sec * 1000000000ull + q.tv_nsec;
        if (pt && now - pt > 150000000ull) {
            char p[1200]; snprintf(p, sizeof p, "%s/prof_%05d.txt", getenv("NFS_COV"), n);
            FILE *f = fopen(p, "w");
            if (f) {
                fprintf(f, "# frame %.1f ms, samples of 100 us\n", (now - pt) / 1e6);
                for (int r = 0; r < 30; r++) {
                    int b = -1; for (int i = 0; i < 4096; i++) if (ps_fn[i] && (b < 0 || ps_n[i] > ps_n[b])) b = i;
                    if (b < 0 || !ps_n[b]) break;
                    fprintf(f, "%x %u\n", ps_fn[b], ps_n[b]); ps_n[b] = 0;
                }
                fclose(f);
            }
        }
        memset(ps_fn, 0, sizeof ps_fn); memset(ps_n, 0, sizeof ps_n); pt = now;
    }
    if (on <= 0 || n % every) return;
    char p[1200]; snprintf(p, sizeof p, "%s/cov_%05d.txt", dir, n);
    FILE *f = fopen(p, "w");
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
    if (f) fprintf(f, "# seconds %.3f frames %d\n", t_last ? (now - t_last) / 1e9 : 0.0, every);
    t_last = now;
    for (int i = 0; i < CAP; i++) { uint32_t v = __atomic_exchange_n(&set[i], 0, __ATOMIC_RELAXED), k = __atomic_exchange_n(&cnt[i], 0, __ATOMIC_RELAXED); if (v && f) fprintf(f, "%x %u\n", v, k); }
    if (f) fclose(f);
}
