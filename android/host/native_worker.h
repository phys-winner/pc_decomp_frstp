#pragma once
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
/* Standalone: also used by the renderer and converter DSOs before the runtime is loaded. */
#include <sched.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/resource.h>
#include <errno.h>

static inline void fp_native_worker(const char *name, int background) {
    int saved = errno;
    unsigned capacity[CPU_SETSIZE] = {0}, low = 0, high = 0;
    cpu_set_t online, requested, actual;
    CPU_ZERO(&online); CPU_ZERO(&requested);
    for (unsigned cpu = 0; cpu < CPU_SETSIZE; ++cpu) {
        char path[128]; unsigned active = 1;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/online", cpu);
        FILE *f = fopen(path, "r");
        if (f) { if (fscanf(f, "%u", &active) != 1) active = 0; fclose(f); }
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/cpu_capacity", cpu);
        f = fopen(path, "r");
        if (f) { if (fscanf(f, "%u", &capacity[cpu]) != 1) capacity[cpu] = 0; fclose(f); }
        else {
            snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u", cpu);
            if (access(path, F_OK)) break;
        }
        if (!active) continue;
        CPU_SET(cpu, &online);
        if (capacity[cpu] && (!low || capacity[cpu] < low)) low = capacity[cpu];
        if (capacity[cpu] > high) high = capacity[cpu];
    }
    for (unsigned cpu = 0; cpu < CPU_SETSIZE; ++cpu) if (CPU_ISSET(cpu, &online)) {
        if (background ? capacity[cpu] && capacity[cpu] == low
                       : capacity[cpu] > low && capacity[cpu] < high) CPU_SET(cpu, &requested);
    }
    /* Two-tier, symmetric or unknown topology: restore the Android UI thread's mask,
     * rather than retaining the guest parent's prime-only affinity. */
    if (!CPU_COUNT(&requested) && sched_getaffinity(getpid(), sizeof(requested), &requested)) requested = online;
    int status = CPU_COUNT(&requested) ? sched_setaffinity(0, sizeof(requested), &requested) : -1;
    int read_status = sched_getaffinity(0, sizeof(actual), &actual);
    if (status || read_status || !CPU_EQUAL(&actual, &requested))
        fprintf(stderr, "[cores] native=%s affinity_mismatch set=%d read=%d\n", name, status, read_status);
    if (background) setpriority(PRIO_PROCESS, 0, 10);
    errno = saved;
}

/* Give opaque driver/audio workers the offload mask at birth, then restore their caller. */
static inline int fp_native_begin(cpu_set_t *previous, const char *name) {
    int valid = !sched_getaffinity(0, sizeof(*previous), previous);
    if (valid) fp_native_worker(name, 0);
    return valid;
}
static inline void fp_native_end(const cpu_set_t *previous, int valid) {
    if (valid) {
        int saved = errno;
        cpu_set_t actual;
        int status = sched_setaffinity(0, sizeof(*previous), previous);
        int read_status = sched_getaffinity(0, sizeof(actual), &actual);
        if (status || read_status || !CPU_EQUAL(previous, &actual))
            fprintf(stderr, "[cores] native=caller-restore affinity_mismatch set=%d read=%d\n", status, read_status);
        errno = saved;
    }
}
#ifdef __cplusplus
struct FpNativeScope {
    cpu_set_t previous;
    int valid;
    explicit FpNativeScope(const char *name) : valid(fp_native_begin(&previous, name)) {}
    ~FpNativeScope() { fp_native_end(&previous, valid); }
};
#endif
