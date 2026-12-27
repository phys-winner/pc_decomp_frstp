/* Adreno: raise the clock of the GPU at the end of a rest.  While the still city is left out the GPU is almost idle and falls to its
 * lowest step; its governor needs 150-200 ms of load before the first step up, and the first city frames of a drag take two or three
 * display periods.  The kernel driver (KGSL) knows a power constraint for a context: with it, a submission raises the clock at once,
 * for about 80 ms, within the thermal limit; then the governor goes on from there.  This file has a context of its own for that and
 * submits a command that does nothing; the renderer's context is not touched.  Nothing happens on other GPUs or when a call fails.
 * The process's end closes the context and with it the constraint. */
#pragma once
#ifdef __ANDROID__
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "native_worker.h"

/* The parts of the driver's interface (msm_kgsl.h) that are used, 64-bit layout. */
struct kick_context { uint32_t flags, id; };
struct kick_property { uint32_t type; void *value; uint64_t size; };
struct kick_constraint { uint32_t type, context; void *data; uint64_t size; };
struct kick_memory { uint32_t id, flags; uint64_t size, map_size, address, reserved[2]; };
struct kick_object { uint64_t offset, address, size; uint32_t flags, id; };
struct kick_command {
    uint64_t flags, commands; uint32_t command_size, command_count;
    uint64_t objects; uint32_t object_size, object_count;
    uint64_t syncs; uint32_t sync_size, sync_count, context, timestamp;
};
_Static_assert(sizeof(struct kick_property) == 24 && sizeof(struct kick_constraint) == 24 && sizeof(struct kick_memory) == 48 &&
               sizeof(struct kick_object) == 32 && sizeof(struct kick_command) == 64, "layout of msm_kgsl.h");
#define KICK_CONTEXT_CREATE _IOWR(0x09, 0x13, struct kick_context)
#define KICK_SET_PROPERTY _IOW(0x09, 0x32, struct kick_property)
#define KICK_MEMORY_ALLOC _IOWR(0x09, 0x34, struct kick_memory)
#define KICK_COMMAND _IOWR(0x09, 0x4A, struct kick_command)
#define KICK_POWER 0x800u          /* KGSL_CONTEXT_PWR_CONSTRAINT, of the context and of the submission */
#define KICK_WORDS 64u
#define KICK_PERIOD_US 60000       /* renews the 80 ms of the constraint */

static struct { int fd; uint32_t context, memory; uint64_t address; } kick = {-1, 0, 0, 0};
static sem_t kick_wanted;
static _Atomic int kick_state;     /* 0 not started, 1 ready or starting, -1 off for this run */
static _Atomic unsigned kick_times;

static int kick_call(unsigned long request, void *data) {
    int result;
    do result = ioctl(kick.fd, request, data); while (result == -1 && errno == EINTR);
    return result;
}
static const char *kick_open(void) {
    kick.fd = open("/dev/kgsl-3d0", O_RDWR | O_CLOEXEC);
    if (kick.fd < 0) return "open";
    struct kick_context context = {.flags = KICK_POWER | 0x2 | 0x10 | 0x40 | 0x200 | 0x40000}; /* no GMEM, preamble, own timestamps, no recovery, no snapshot */
    if (kick_call(KICK_CONTEXT_CREATE, &context)) return "context";
    kick.context = context.id;
    uint32_t level = 1; /* KGSL_CONSTRAINT_PWR_MAX */
    struct kick_constraint constraint = {.type = 1, .context = context.id, .data = &level, .size = sizeof(level)};
    struct kick_property property = {.type = 0x12, .value = &constraint, .size = sizeof(constraint)};
    if (kick_call(KICK_SET_PROPERTY, &property)) return "constraint";
    struct kick_memory memory = {.flags = 1u << 24 /* the GPU only reads it; write-combined */, .size = 4096};
    if (kick_call(KICK_MEMORY_ALLOC, &memory) || !memory.address) return "memory";
    uint64_t size = memory.map_size ? memory.map_size : memory.size;
    uint32_t *words = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, kick.fd, (off_t)memory.id * sysconf(_SC_PAGESIZE));
    if (words == MAP_FAILED) return "map";
    for (unsigned i = 0; i < KICK_WORDS; i += 2) { words[i] = 0x70100001u; words[i + 1] = 0; } /* CP_NOP with one word */
    atomic_thread_fence(memory_order_seq_cst);
    munmap(words, size);
    kick.memory = memory.id;
    kick.address = memory.address;
    return NULL;
}
static int kick_submit(void) {
    struct kick_object object = {.address = kick.address, .size = KICK_WORDS * 4, .flags = 1, .id = kick.memory};
    struct kick_command command = {.flags = 0x4 | KICK_POWER, .commands = (uintptr_t)&object, .command_size = sizeof(object), .command_count = 1, .context = kick.context};
    return kick_call(KICK_COMMAND, &command);
}
/* A thread of its own: the submission takes the driver's lock and may wait for the GPU's controller. */
static void *kick_main(void *unused) {
    (void)unused;
    fp_native_worker("gpu-kick", 0);
    pthread_setname_np(pthread_self(), "fp-gpu-kick");
    const char *failed = kick_open();
    int error = errno;
    if (!failed) fprintf(stderr, "FP_GPU_KICK ready context=%u\n", kick.context);
    while (!failed) {
        while (sem_wait(&kick_wanted)) {}
        while (!sem_trywait(&kick_wanted)) {}
        for (unsigned i = atomic_load_explicit(&kick_times, memory_order_relaxed); i && !failed; --i) {
            if (kick_submit()) { failed = "submission"; error = errno; }
            else usleep(KICK_PERIOD_US);
        }
    }
    atomic_store(&kick_state, -1);
    fprintf(stderr, "FP_GPU_KICK off: %s (%s)\n", failed, strerror(error));
    if (kick.fd >= 0) close(kick.fd);
    return NULL;
}
/* When a rest begins: the context is made once, long before it is needed. */
static void kick_prepare(void) {
    int none = 0;
    pthread_t thread;
    if (atomic_load_explicit(&kick_state, memory_order_relaxed) || !atomic_compare_exchange_strong(&kick_state, &none, 1)) return;
    if (sem_init(&kick_wanted, 0, 0) || pthread_create(&thread, NULL, kick_main, NULL)) atomic_store(&kick_state, -1);
    else pthread_detach(thread);
}
/* Any thread, at the first input after a rest: `times` submissions, 60 ms apart. */
static void kick_now(unsigned times) {
    if (!times || atomic_load(&kick_state) != 1) return;
    atomic_store_explicit(&kick_times, times, memory_order_relaxed);
    sem_post(&kick_wanted);
}
#else
static inline void kick_prepare(void) {}
static inline void kick_now(unsigned times) { (void)times; }
#endif
