#pragma once
#include <stdint.h>
/* Runtime sampled-only textures include glyph atlases. Their texel grid and the
 * engine's glyph coordinates cannot safely be changed from a texture descriptor.
 * Keep runtime shrinking opt-in; preserve the established initial-art quality. */
#define FP_RDVK_RUNTIME_ATLAS_DEFAULT 0u
#define FP_RDVK_UI_TEXTURE_LIMIT_DEFAULT 2048u
#define FP_C3_WORLD_EDGE_DEFAULT 256u
#define FP_C3_REPORTED_VRAM_DEFAULT 256u
#define FP_C3_SMALL_BUDGET_DEFAULT 0u
/* The physical RAM reading excludes reserved memory; zero means unknown.
 * Shared here so renderer cache header hashing includes the RAM-class policy. */
static inline unsigned fp_c3_small_ram(uint64_t kib) {
    return kib != 0 && kib <= UINT64_C(8)*1024*1024;
}
static inline unsigned fp_c3_default_world_edge(uint64_t kib) {
    return fp_c3_small_ram(kib) ? FP_C3_WORLD_EDGE_DEFAULT : 0u;
}
static inline unsigned fp_c3_use_small_budget(uint64_t kib,unsigned requested) {
    return requested && fp_c3_small_ram(kib);
}
