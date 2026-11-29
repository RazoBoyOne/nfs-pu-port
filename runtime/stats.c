/* Performance numbers for the HUD, sampled twice a second on a background thread:
   process CPU (100% = one core, like Activity Monitor), memory footprint (Activity Monitor's
   "Memory"), GPU utilization (IOAccelerator "Device Utilization %"). */
#include <stdint.h>
#include <stdbool.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>
#include <sys/resource.h>
#include <mach/mach.h>
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
#include <libproc.h>
#include <string.h>

volatile float stat_cpu = -1, stat_gpu = -1, stat_ram_mb = -1;
volatile float stat_game_w = -1, stat_sys_w = -1;   /* the game's CPU power; the whole Mac (SMC, or battery drain) */
volatile float stat_cpu_c = -1, stat_gpu_c = -1;    /* hottest CPU / GPU die sensor, deg C (SMC Tp/Te, Tg) */

/* SMC (AppleSMC user client, readable without root): "PSTR" = total system power, float watts */
typedef struct { char major, minor, build, reserved; uint16_t release; } SMCVers;
typedef struct { uint16_t version, length; uint32_t cpu, gpu, mem; } SMCPLimit;
typedef struct { uint32_t size, type; char attr; } SMCKeyInfo;
typedef struct { uint32_t key; SMCVers vers; SMCPLimit plimit; SMCKeyInfo info; char result, status, cmd; uint32_t data32; uint8_t bytes[32]; } SMCData;
static io_connect_t smc;
static bool smc_read(const char *k, float *out) {
    if (!smc) {
        io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSMC"));
        if (!s) return false;
        kern_return_t r = IOServiceOpen(s, mach_task_self(), 0, &smc);
        IOObjectRelease(s);
        if (r != KERN_SUCCESS) { smc = 0; return false; }
    }
    SMCData in = {0}, o = {0}; size_t n = sizeof o;
    in.key = (uint32_t)k[0] << 24 | (uint32_t)k[1] << 16 | (uint32_t)k[2] << 8 | (uint32_t)k[3];
    in.cmd = 9;   /* key info */
    if (IOConnectCallStructMethod(smc, 2, &in, sizeof in, &o, &n) != KERN_SUCCESS || o.result) return false;
    in.info.size = o.info.size; in.cmd = 5;   /* read bytes */
    uint32_t type = o.info.type;
    memset(&o, 0, sizeof o); n = sizeof o;
    if (IOConnectCallStructMethod(smc, 2, &in, sizeof in, &o, &n) != KERN_SUCCESS || o.result) return false;
    if (type != ('f' << 24 | 'l' << 16 | 't' << 8 | ' ') || in.info.size != 4) return false;
    memcpy(out, o.bytes, 4);
    return *out >= 0 && *out < 1000;
}
/* temperature sensors: SMC keys Tp* / Te* (CPU clusters) and Tg* (GPU), float deg C; found once by
   walking the key list (names differ between chip generations) */
#define FLT ('f' << 24 | 'l' << 16 | 't' << 8 | ' ')
static uint32_t tkeys[2][128]; static int ntkeys[2] = {-1, -1};
static bool smc_call(SMCData *in, SMCData *o) {
    size_t n = sizeof *o; memset(o, 0, sizeof *o);
    return IOConnectCallStructMethod(smc, 2, in, sizeof *in, o, &n) == KERN_SUCCESS && !o->result;
}
static void temps_find(void) {
    float dummy; ntkeys[0] = ntkeys[1] = 0;
    if (!smc && !smc_read("PSTR", &dummy) && !smc) return;
    SMCData in = {0}, o;
    in.key = '#' << 24 | 'K' << 16 | 'E' << 8 | 'Y'; in.cmd = 9;
    if (!smc_call(&in, &o)) return;
    in.info.size = o.info.size; in.cmd = 5;
    if (!smc_call(&in, &o)) return;
    uint32_t n = (uint32_t)o.bytes[0] << 24 | o.bytes[1] << 16 | o.bytes[2] << 8 | o.bytes[3];
    for (uint32_t i = 0; i < n && i < 10000; i++) {
        SMCData q = {0}; q.cmd = 8; q.data32 = i;
        if (!smc_call(&q, &o)) continue;
        uint32_t k = o.key; char c0 = k >> 24, c1 = k >> 16;
        int g = c0 != 'T' ? -1 : (c1 == 'p' || c1 == 'e') ? 0 : c1 == 'g' ? 1 : -1;
        if (g < 0 || ntkeys[g] >= 128) continue;
        SMCData r = {0}; r.key = k; r.cmd = 9;
        if (!smc_call(&r, &o) || o.info.type != FLT || o.info.size != 4) continue;
        tkeys[g][ntkeys[g]++] = k;
    }
}
static float temp_max(int g) {
    float best = -1;
    for (int i = 0; i < ntkeys[g]; i++) {
        SMCData in = {0}, o; in.key = tkeys[g][i]; in.cmd = 5; in.info.size = 4;
        float f;
        if (!smc_call(&in, &o)) continue;
        memcpy(&f, o.bytes, 4);
        if (f > 5 && f < 150 && f > best) best = f;
    }
    return best;
}
/* battery drain in watts while on battery (fallback when the SMC key is not there) */
static float battery_w(void) {
    io_service_t s = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("AppleSmartBattery"));
    if (!s) return -1;
    float w = -1;
    CFNumberRef a = IORegistryEntryCreateCFProperty(s, CFSTR("Amperage"), kCFAllocatorDefault, 0);
    CFNumberRef v = IORegistryEntryCreateCFProperty(s, CFSTR("Voltage"), kCFAllocatorDefault, 0);
    CFBooleanRef ext = IORegistryEntryCreateCFProperty(s, CFSTR("ExternalConnected"), kCFAllocatorDefault, 0);
    int64_t ma = 0, mv = 0;
    if (a && v && CFNumberGetValue(a, kCFNumberSInt64Type, &ma) && CFNumberGetValue(v, kCFNumberSInt64Type, &mv) && !(ext && CFBooleanGetValue(ext)) && ma < 0)
        w = (float)(-ma * mv) / 1e6f;
    if (a) CFRelease(a); if (v) CFRelease(v); if (ext) CFRelease(ext);
    IOObjectRelease(s);
    return w;
}

static int gpu_utilization(void) {
    io_iterator_t it;
    if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &it) != KERN_SUCCESS) return -1;
    int best = -1;
    for (io_object_t e; (e = IOIteratorNext(it)); IOObjectRelease(e)) {
        CFDictionaryRef ps = IORegistryEntryCreateCFProperty(e, CFSTR("PerformanceStatistics"), kCFAllocatorDefault, 0);
        if (!ps) continue;
        CFNumberRef n = CFDictionaryGetValue(ps, CFSTR("Device Utilization %"));
        int v;
        if (n && CFNumberGetValue(n, kCFNumberIntType, &v) && v > best) best = v;
        CFRelease(ps);
    }
    IOObjectRelease(it);
    return best;
}

static void *sampler(void *arg) {
    uint64_t last_wall = 0, last_cpu = 0, last_nj = 0;
    for (;;) {
        struct rusage ru; getrusage(RUSAGE_SELF, &ru);
        uint64_t cpu = (uint64_t)(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000000 + ru.ru_utime.tv_usec + ru.ru_stime.tv_usec;
        uint64_t wall = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000;
        uint64_t prev_wall = last_wall;
        if (last_wall) stat_cpu = 100.0f * (float)(cpu - last_cpu) / (float)(wall - last_wall);
        last_wall = wall; last_cpu = cpu;
        task_vm_info_data_t vm; mach_msg_type_number_t cnt = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &cnt) == KERN_SUCCESS)
            stat_ram_mb = vm.phys_footprint / (1024.0f * 1024.0f);
        stat_gpu = gpu_utilization();
        struct rusage_info_v6 ri;
        if (proc_pid_rusage(getpid(), RUSAGE_INFO_V6, (rusage_info_t *)&ri) == 0) {
            if (last_nj && prev_wall && wall > prev_wall && ri.ri_energy_nj >= last_nj) stat_game_w = (float)(ri.ri_energy_nj - last_nj) / ((float)(wall - prev_wall) * 1000.0f);   /* nJ per us -> mW -> W */
            last_nj = ri.ri_energy_nj;
        }
        float p;
        stat_sys_w = smc_read("PSTR", &p) ? p : battery_w();
        if (ntkeys[0] < 0) temps_find();
        stat_cpu_c = temp_max(0); stat_gpu_c = temp_max(1);
        usleep(500000);
    }
    return NULL;
}

void stats_start(void) {
    static bool started;
    if (started) return;
    started = true;
    pthread_t t; pthread_create(&t, NULL, sampler, NULL); pthread_detach(t);
}
