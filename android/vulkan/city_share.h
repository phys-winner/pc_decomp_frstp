/* The still city: shared between the game thread, which decides per frame whether the engine renders the city
 * (android/host/city_reuse.h), and the renderer, which keeps the last finished picture of it and puts it back in frames
 * without the city (android/vulkan/lib/city_picture.cpp).  Every field has one writer and is accessed atomically. */
#pragma once
#include <stdint.h>
typedef struct fp_city_share {
    uint32_t want;       /* game thread: number of the picture the renderer is to keep, 0 = none */
    uint32_t kept;       /* renderer: number of the picture it holds, 0 = none */
    uint32_t presented;  /* renderer: frames presented */
    uint32_t restored;   /* renderer: frames that got the kept picture */
    uint32_t missed;     /* renderer: frames without the city, without the picture and without a covering screen */
    /* Game thread, by number of the engine's frame (FP_CITY_FRAME_*) modulo 16: that number + 1 when the city was left out of this
     * very frame and the kept picture belongs under its interface. */
    uint32_t left_out[16];
    /* debug.fp.city_reuse=3: the city is drawn, and the renderer compares it with the picture that would have been shown.
     * By number of the frame as above: that number + 1, and the picture, 0 = the rule wanted the city. */
    uint32_t audit_frame[16], audit_picture[16];
} fp_city_share;
/* Frames the game thread has handed over, and frames the render thread has finished: equal numbers name the same frame. */
#define FP_CITY_FRAME_QUEUED UINT64_C(0x142982F98)
#define FP_CITY_FRAME_DONE UINT64_C(0x142982FA8)
#define FP_CITY_LOAD(field) __atomic_load_n(&(field), __ATOMIC_ACQUIRE)
#define FP_CITY_STORE(field, value) __atomic_store_n(&(field), (value), __ATOMIC_RELEASE)
