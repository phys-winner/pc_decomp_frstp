#pragma once
#include "cpu64.h"
#include <stddef.h>
void fp_debug_tick(CPU *cpu, uint64_t panels, int gameplay_ready);
void fp_debug_reset(void);
unsigned frostpunk_debug_state(void);
int frostpunk_debug_submit(const char *id, uint64_t epoch);
size_t frostpunk_debug_snapshot(char *output, size_t capacity);
void frostpunk_debug_modal(int visible);
