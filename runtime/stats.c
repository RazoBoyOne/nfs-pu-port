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

volatile float stat_cpu = -1, stat_gpu = -1, stat_ram_mb = -1;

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
    uint64_t last_wall = 0, last_cpu = 0;
    for (;;) {
        struct rusage ru; getrusage(RUSAGE_SELF, &ru);
        uint64_t cpu = (uint64_t)(ru.ru_utime.tv_sec + ru.ru_stime.tv_sec) * 1000000 + ru.ru_utime.tv_usec + ru.ru_stime.tv_usec;
        uint64_t wall = clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000;
        if (last_wall) stat_cpu = 100.0f * (float)(cpu - last_cpu) / (float)(wall - last_wall);
        last_wall = wall; last_cpu = cpu;
        task_vm_info_data_t vm; mach_msg_type_number_t cnt = TASK_VM_INFO_COUNT;
        if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&vm, &cnt) == KERN_SUCCESS)
            stat_ram_mb = vm.phys_footprint / (1024.0f * 1024.0f);
        stat_gpu = gpu_utilization();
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
