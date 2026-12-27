#pragma once
#include <stdint.h>
/* A still picture nobody touches (main menu, a stopped city clock) does not need the full frame rate.
 * From twice FP_IDLE_RATE on, every N-th interval of the limit is presented then: the cadence on the panel stays even,
 * and at least FP_IDLE_RATE frames a second remain for snow, smoke and menu effects.  A limit between the two has no such
 * fraction and drops to FP_IDLE_RATE itself, which divides the usual 60, 90 and 120 Hz; before, 40 cost more than 60. */
#define FP_IDLE_RATE 30u
#define FP_IDLE_AFTER_NS UINT64_C(3000000000)
/* The user interface reports a still picture from its passes.  When those stop without a last report (a video, a screen
 * without interface), the old report ends by itself: `seen` is the time of the last one, 0 when the picture moved. */
#define FP_STILL_MAX_AGE_NS UINT64_C(250000000)
static inline unsigned fp_still_now(uint64_t now, uint64_t seen) { return seen && (now < seen || now - seen < FP_STILL_MAX_AGE_NS); }
static inline uint64_t fp_rate_interval_ns(uint32_t rate) { return (UINT64_C(1000000000) + rate - 1) / rate; }
/* Time from one frame to the next: the interval of the limit, or the longer idle one. */
static inline uint64_t fp_frame_interval_ns(uint32_t limit, uint64_t now, uint64_t activity) {
    uint64_t interval = fp_rate_interval_ns(limit);
    if (now < activity || now - activity < FP_IDLE_AFTER_NS || limit <= FP_IDLE_RATE) return interval;
    return limit < 2u * FP_IDLE_RATE ? fp_rate_interval_ns(FP_IDLE_RATE) : limit / FP_IDLE_RATE * interval;
}
