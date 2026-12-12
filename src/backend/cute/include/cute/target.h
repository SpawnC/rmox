//target.h
#ifndef NCG_TARGET_H
#define NCG_TARGET_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    NCG_TARGET_X86_64 = 0
} NcgTargetKind;

typedef struct NcgTarget {
    NcgTargetKind kind;
    int ptr_size;
    int stack_align;
    int call_arg_regs; 
} NcgTarget;

void ncg_target_x86_64(NcgTarget *out);

#endif
