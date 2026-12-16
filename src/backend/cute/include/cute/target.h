//target.h
#ifndef NCG_TARGET_H
#define NCG_TARGET_H

#include "machine.h"
#include <stddef.h>
#include <stdint.h>

typedef enum {
    NCG_TARGET_X86_64 = 0
} NcgTargetKind;

//
// Target description + encode hook.
// Mid-end / codegen call ncg_encode(); arch bytes live behind encode().
//

typedef struct NcgTarget {
    NcgTargetKind kind;
    int ptr_size;
    int stack_align;
    int call_arg_regs;
    const char *name;
    //
    // Encode one NcgInst to machine bytes for this target.
    //
    int (*encode)(NcgBuf *buf, const NcgInst *ins);
} NcgTarget;

void ncg_target_init_x86_64(NcgTarget *out);
const NcgTarget *ncg_target_x86_64(void);
const NcgTarget *ncg_target_current(void);
void ncg_target_set(const NcgTarget *t);

const char *ncg_target_name(const NcgTarget *t);
int ncg_target_is_x86_64(const NcgTarget *t);

int ncg_encode(NcgBuf *buf, const NcgInst *ins);

#endif
