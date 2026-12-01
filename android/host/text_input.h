#pragma once
#include "cpu64.h"
/* Submit copies an IME command; the original UI thread applies it to the same editor. */
int frostpunk_mobile_text_submit(unsigned action,const uint16_t *text,unsigned units,unsigned before,unsigned after);
void fp_mobile_text_process(CPU *cpu);
void frostpunk_mobile_text_cancel(void);
int frostpunk_mobile_text_editing(void);
uint64_t frostpunk_mobile_text_snapshot(uint16_t *text,unsigned *units,unsigned *maximum);
int frostpunk_mobile_text_labels(uint64_t token,uint16_t labels[3][256],unsigned lengths[3]);
int frostpunk_mobile_text_replace(uint64_t token,const uint16_t *text,unsigned units,unsigned start,unsigned end,int commit);
void frostpunk_mobile_ime_viewport(float fraction);
float fp_mobile_ime_visible_fraction(void);
/* UI-thread only: validates the live registry and visible editing ancestors. */
uint64_t fp_mobile_text_focused_editor(void);
