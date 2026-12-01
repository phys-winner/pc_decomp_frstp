#pragma once
#include <stdint.h>
#include "texture_memory_defaults.h"
/* Byte limits have a zero kill switch. Independent of presents and UI sizing. */
/* V6: one-frame/pressure policies failed Q33 and serialized city rendering.
 * Keep experiments opt-in; RAM class alone does not establish zero FPS cost. */
static inline uint64_t fp_c3_load_default_mb(uint64_t ram_kib) { (void)ram_kib;return 0u; }
static inline int fp_c3_load_pressure(uint64_t pending,uint64_t incoming,uint64_t limit) {
    return limit && (pending>=limit || incoming>=limit-pending);
}
static inline unsigned fp_c3_resident_world_edge(uint64_t ram_kib) {(void)ram_kib;return 0u;}
static inline unsigned fp_c3_frame_slots(uint64_t ram_kib,unsigned requested) {
    (void)ram_kib;
    if(requested==UINT32_MAX)return 3u;
    return requested>=1&&requested<=3?requested:3u;
}
static inline unsigned fp_c3_batch_ops(uint64_t ram_kib) {(void)ram_kib;return 0u;}
static inline int fp_c3_map_trim_default(uint64_t ram_kib,int panvk) {return panvk&&fp_c3_small_ram(ram_kib);}
static inline int fp_c3_distant_level(int level,int first,unsigned count,unsigned available) {
    return available&&first>0&&count<=64&&(unsigned)first<count&&level>=first&&(unsigned)level<count;
}
