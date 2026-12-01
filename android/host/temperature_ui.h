#pragma once
#include "cpu64.h"
void fp_temperature_ui_before(CPU *cpu);
int fp_temperature_ui_position(CPU *cpu,void (*original)(CPU*));
void fp_temperature_ui_gather(CPU *cpu,void (*original)(CPU*));
