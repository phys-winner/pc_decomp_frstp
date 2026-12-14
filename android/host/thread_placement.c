/* Thread placement on asymmetric CPUs.
 *
 * The guest main thread is the frame's critical path: in a developed city it is busy for the whole
 * frame.  On a phone with one prime core, several middle cores and little cores the scheduler kept
 * it on the prime core only about 80 % of the time (Snapdragon 8s Gen 3: the rest on a Cortex-A720,
 * which runs this code about a quarter slower), and the render thread shared the middle cores.
 *
 * Once the picture runs, the main thread is restricted to the CPUs of the highest capacity and the
 * render thread to the other big cores, so the two never compete for the prime core.  Nothing is
 * changed on a symmetric CPU or when the kernel does not report capacities.  The guest sees the
 * same processor count as before: win64_system.c reads it from /sys/devices/system/cpu/online.
 *
 * The legacy debug pin is off by default. core_fight=auto enables a monitored main-thread pin;
 * on HyperOS the launcher selects auto unless the player saved another choice. FP has parallel
 * Win64 guest threads, not BS's serialized guest lock: only the existing main-thread policy is
 * monitored, by reading its affinity at 100 Hz rather than sampling a borrowed guest machine.
 *
 * Previously measured on 2026-11-14 it relieved the main thread (96 % -> 94 % busy on the
 * Snapdragon phone) but took the prime core's spare time from the render thread (84 % -> 92 %), which
 * is the tighter of the two there, and the frame rate did not move.  debug.fp.pin=1 turns it on.
 */
#define _GNU_SOURCE
#include "thread_placement.h"
#include "native_worker.h"
#include <pthread.h>
#include <string.h>
#include <time.h>
#define PORT_CORES_IMPLEMENTATION
#include "port_cores.h"
#include <errno.h>
#include <inttypes.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

static _Atomic pid_t main_thread;
static _Atomic unsigned frames;
static _Atomic int reported;

static cpu_set_t android_mask;
static int android_mask_valid, fight_enabled, pool_forced;
static _Atomic int policy; /* 0 prime, 1 fast-pool, 2 android-fallback */
static void configure_fight(void);
void fp_thread_placement_main(void) {
    atomic_store_explicit(&main_thread, gettid(), memory_order_relaxed);
    android_mask_valid = !sched_getaffinity(0, sizeof(android_mask), &android_mask);
    configure_fight();
    setenv("FROSTPUNK_CORE_POLICY", "android", 1);
}
const char *frostpunk_core_policy(void) {
    int p = atomic_load(&policy);
    return p == 2 ? "android-fallback" : p == 1 ? "fast-pool" : "prime";
}
static void configure_fight(void) {
    const char *option = getenv("PORT_OPTION_CORE_FIGHT"), *source = getenv("PORT_OPTION_SOURCE_CORE_FIGHT");
    fight_enabled = port_core_fight_mode(option, getenv("VOID_GUEST_CORE_FIGHT"), getenv("VOID_GUEST_CORE_POOL"), &pool_forced);
    fprintf(stderr, "[cores] core_fight=%s (source: %s) detection=%d forced=%d\n",
            option ? option : "off", source ? source : "default", fight_enabled, pool_forced);
}

static int placement_enabled(void) {
    static _Atomic int mode = -1;
    int value = atomic_load_explicit(&mode, memory_order_relaxed);
    if (value < 0) {
        value = 0;
#ifdef __ANDROID__
        char text[PROP_VALUE_MAX] = {0}; int saved = errno;
        if (__system_property_get("debug.fp.pin", text) > 0) value = text[0] != '0';
        errno = saved;
#endif
        atomic_store_explicit(&mode, value, memory_order_relaxed);
    }
    return value || fight_enabled;
}

/* Masks of the CPUs with the highest capacity and of all big CPUs (at least 60 % of it). */
static long core_read(unsigned cpu, const char *leaf);
static int capacity_masks(uint64_t *prime, uint64_t *big) {
    unsigned capacity[64] = {0}, highest = 0, known = 0;
    uint64_t online = 0;
    for (unsigned cpu = 0; cpu < 64; ++cpu) {
        char path[96];
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u", cpu);
        if (access(path, F_OK)) continue;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/online", cpu);
        if (!access(path, F_OK) && core_read(cpu, "online") == 0) continue;
        online |= UINT64_C(1) << cpu;
        capacity[cpu] = (unsigned)core_read(cpu, "cpu_capacity");
        if (capacity[cpu]) ++known;
    }
    for (unsigned cpu = 0; cpu < 64; ++cpu) if (online >> cpu & 1) {
        if (!known) capacity[cpu] = (unsigned)core_read(cpu, "cpufreq/cpuinfo_max_freq");
        if (capacity[cpu] > highest) highest = capacity[cpu];
    }
    *prime = *big = 0;
    if (!highest) return 0;
    for (unsigned cpu = 0; cpu < 64; ++cpu) if (online >> cpu & 1) {
        if (capacity[cpu] == highest) *prime |= UINT64_C(1) << cpu;
        if ((uint64_t)capacity[cpu] * 10 >= (uint64_t)highest * 6) *big |= UINT64_C(1) << cpu;
    }
    return 1;
}

static void start_core_monitor(uint64_t prime);

static int restrict_thread(pid_t tid, uint64_t mask) {
    cpu_set_t set; CPU_ZERO(&set);
    for (unsigned cpu = 0; cpu < 64; ++cpu) if (mask >> cpu & 1) CPU_SET(cpu, &set);
    return sched_setaffinity(tid, sizeof(set), &set) ? errno : 0;
}

void frostpunk_thread_placement_frame(void) {
    unsigned frame = atomic_fetch_add_explicit(&frames, 1, memory_order_relaxed) + 1;
    /* Four seconds into the picture, then once a minute against changes from outside. */
    if (frame != 240 && (fight_enabled || frame % 3600)) return;
    int saved = errno;
    pid_t main_tid = atomic_load_explicit(&main_thread, memory_order_relaxed), render_tid = gettid();
    uint64_t prime = 0, big = 0;
    if (placement_enabled() && main_tid && capacity_masks(&prime, &big) && prime) {
        int main_status = restrict_thread(main_tid, prime);
        int render_status = main_tid != render_tid && (big & ~prime) ? restrict_thread(render_tid, big & ~prime) : 0;
        setenv("FROSTPUNK_CORE_POLICY", "prime", 1);
        if (fight_enabled) start_core_monitor(prime);
        if (!atomic_exchange_explicit(&reported, 1, memory_order_relaxed))
            fprintf(stderr, "FP_THREAD_PLACEMENT main_tid=%d main_mask=0x%" PRIx64 " status=%d render_tid=%d render_mask=0x%" PRIx64 " status=%d\n",
                    (int)main_tid, prime, main_status, (int)render_tid, big & ~prime, render_status);
    } else if (!atomic_exchange_explicit(&reported, 1, memory_order_relaxed)) {
        fprintf(stderr, "FP_THREAD_PLACEMENT unchanged enabled=%d main_tid=%d prime_mask=0x%" PRIx64 " big_mask=0x%" PRIx64 "\n",
                placement_enabled(), (int)main_tid, prime, big);
    }
    errno = saved;
}


static uint64_t core_now(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static long core_read(unsigned cpu, const char *leaf) {
    char path[160]; long value = 0;
    snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/%s", cpu, leaf);
    FILE *f = fopen(path, "r");
    if (f) { if (fscanf(f, "%ld", &value) != 1) value = 0; fclose(f); }
    return value;
}
static uint64_t pool_read(uint64_t *online) {
    port_core_cpu cpus[64] = {{0}}; unsigned char chosen[64]; *online = 0;
    for (unsigned i = 0; i < 64; ++i) {
        char path[96]; snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u", i);
        if (access(path, F_OK)) continue;
        snprintf(path, sizeof(path), "/sys/devices/system/cpu/cpu%u/online", i);
        cpus[i].online = access(path, F_OK) || core_read(i, "online") > 0;
        if (cpus[i].online) *online |= UINT64_C(1) << i;
        cpus[i].capacity = core_read(i, "cpu_capacity");
        cpus[i].max_freq = core_read(i, "cpufreq/cpuinfo_max_freq");
        cpus[i].scaling_max_freq = core_read(i, "cpufreq/scaling_max_freq");
    }
    if (!port_core_pool_select(cpus, 64, chosen)) return 0;
    uint64_t mask = 0;
    for (unsigned i = 0; i < 64; ++i) if (chosen[i]) mask |= UINT64_C(1) << i;
    return mask;
}
static uint64_t affinity_read(pid_t tid) {
    cpu_set_t set; if (sched_getaffinity(tid, sizeof(set), &set)) return 0;
    uint64_t mask = 0;
    for (unsigned i = 0; i < 64; ++i) if (CPU_ISSET(i, &set)) mask |= UINT64_C(1) << i;
    return mask;
}
extern int frostpunk_android_foreground(void) __attribute__((weak));
static void *core_monitor(void *arg) {
    fp_native_worker("core-monitor", 1);
    uint64_t target = (uint64_t)(uintptr_t)arg, accepted = affinity_read(atomic_load(&main_thread));
    if (restrict_thread(atomic_load(&main_thread), target)) accepted = target;
    else accepted = affinity_read(atomic_load(&main_thread));
    uint64_t maintenance = 0, changed_at = 0, summary_at = core_now();
    unsigned corrections = 0, failures = 0;
    port_core_fight fight = {0};
    int learned = pool_forced, suspended = 0;
    for (;;) {
        struct timespec pause = {0, 10000000}; nanosleep(&pause, NULL);
        uint64_t now = core_now(); pid_t tid = atomic_load(&main_thread);
        if (frostpunk_android_foreground && !frostpunk_android_foreground()) {
            suspended = 1; continue;
        }
        if (suspended) {
            suspended = 0;
            if (!learned) memset(&fight, 0, sizeof(fight));
            // Lifecycle restoration is intentional and never counts as a scheduler fight.
            if (!restrict_thread(tid, target)) accepted = affinity_read(tid);
        }
        if (learned && now >= maintenance) {
            /* Sysfs reads are done only after learning, on this background worker. */
            uint64_t online, next = pool_read(&online); maintenance = now + 100000000;
            int offline = (target & online) != target;
            if (next && (atomic_load(&policy) == 0 || (next != target && (offline || now - changed_at >= PORT_CORE_POOL_PAUSE_NS)))) {
                target = next; changed_at = now;
                if (restrict_thread(tid, target)) {
                    ++failures;
                    if (android_mask_valid) sched_setaffinity(tid, sizeof(android_mask), &android_mask);
                    atomic_store(&policy, 2);
                    setenv("FROSTPUNK_CORE_POLICY", "android-fallback", 1);
                    fprintf(stderr, "[cores] pool: rejected policy=android-fallback\n");
                    break;
                }
                accepted = affinity_read(tid); atomic_store(&policy, 1);
                setenv("FROSTPUNK_CORE_POLICY", "fast-pool", 1);
                fprintf(stderr, "[cores] pool: mask=0x%" PRIx64 " accepted=0x%" PRIx64 "\n", target, accepted);
            }
        }
        uint64_t actual = affinity_read(tid);
        if (!actual && errno == ESRCH) break;
        /* Compare against readback: a stable kernel-clipped mask is not a fight. */
        if (actual && actual != accepted) {
            int result = restrict_thread(tid, target); ++corrections;
            if (result) ++failures;
            else accepted = affinity_read(tid);
            if (!learned && port_core_fight_note(&fight, now)) {
                learned = 1;
                fprintf(stderr, "[cores] fight: learned corrections=%u failures=%u\n", corrections, failures);
            }
            if (learned && atomic_load(&policy) == 1 && result) {
                if (android_mask_valid) sched_setaffinity(tid, sizeof(android_mask), &android_mask);
                atomic_store(&policy, 2);
                setenv("FROSTPUNK_CORE_POLICY", "android-fallback", 1);
                fprintf(stderr, "[cores] pool: rejected policy=android-fallback\n"); break;
            }
        }
        if (now - summary_at >= 60000000000ULL) {
            fprintf(stderr, "[cores] summary: policy=%s putbacks/min=%u pin-failures=%u\n",
                    frostpunk_core_policy(), corrections, failures);
            corrections = failures = 0; summary_at = now;
        }
    }
    return NULL;
}
static void start_core_monitor(uint64_t prime) {
    pthread_t thread;
    if (!pthread_create(&thread, NULL, core_monitor, (void *)(uintptr_t)prime)) pthread_detach(thread);
}
