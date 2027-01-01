//machine.h
#ifndef NCG_MACHINE_H
#define NCG_MACHINE_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

//physical register ids for the *current* target.
//names are x86-64 today; AArch64 will map its own bank via targets/aarch64.
//mid-end should treat these as opaque phys regs after regalloc.
typedef enum {
    NCG_REG_RAX = 0, NCG_REG_RCX, NCG_REG_RDX, NCG_REG_RBX,
    NCG_REG_RSP, NCG_REG_RBP, NCG_REG_RSI, NCG_REG_RDI,
    NCG_REG_R8, NCG_REG_R9, NCG_REG_R10, NCG_REG_R11,
    NCG_REG_R12, NCG_REG_R13, NCG_REG_R14, NCG_REG_R15,
    NCG_REG_COUNT
} NcgReg;

typedef enum {
    NCG_OP_NONE = 0,
    NCG_OP_MOV_RR,
    NCG_OP_MOV_RI,
    NCG_OP_MOV_RM,
    NCG_OP_MOV_MR,
    NCG_OP_MOVZX8_RM,
    NCG_OP_SHL_RC,
    NCG_OP_SAR_RC,
    NCG_OP_SHR_RC,
    NCG_OP_ADD_RR,
    NCG_OP_ADD_RI,
    NCG_OP_SUB_RR,
    NCG_OP_SUB_RI,
    NCG_OP_IMUL_RR,
    NCG_OP_XOR_RR,
    NCG_OP_AND_RR,
    NCG_OP_OR_RR,
    NCG_OP_CMP_RR,
    NCG_OP_CMP_RI,
    NCG_OP_TEST_RR,
    NCG_OP_PUSH,
    NCG_OP_POP,
    NCG_OP_RET,
    NCG_OP_CALL_REL,
    NCG_OP_CALL_R,
    NCG_OP_JMP_REL,
    NCG_OP_JZ_REL,
    NCG_OP_JNZ_REL,
    NCG_OP_JL_REL,
    NCG_OP_JLE_REL,
    NCG_OP_JG_REL,
    NCG_OP_JGE_REL,
    NCG_OP_JE_REL,
    NCG_OP_JNE_REL,
    NCG_OP_JB_REL,
    NCG_OP_JBE_REL,
    NCG_OP_JA_REL,
    NCG_OP_JAE_REL,
    NCG_OP_JP_REL,
    NCG_OP_JNP_REL,
    NCG_OP_LEA,
    NCG_OP_LEA_RIP,
    NCG_OP_CQO,
    NCG_OP_IDIV,
    //neutral signed divide: dst = dst / src, dst = dst % src
    NCG_OP_SDIV,
    NCG_OP_UDIV,
    NCG_OP_UREM,
    NCG_OP_SREM,
    NCG_OP_SHL_RI,
    NCG_OP_SAR_RI,
    NCG_OP_SHR_RI,
    NCG_OP_NEG,
    NCG_OP_NOT,
    NCG_OP_LABEL,
    NCG_OP_MOVSD_RM,
    NCG_OP_MOVSD_MR,
    NCG_OP_ADDSS,
    NCG_OP_SUBSS,
    NCG_OP_MULSS,
    NCG_OP_DIVSS,
    NCG_OP_MOVD_XR,
    NCG_OP_MOVD_RX,
    NCG_OP_UCOMISS,
    NCG_OP_ADDSD,
    NCG_OP_SUBSD,
    NCG_OP_MULSD,
    NCG_OP_DIVSD,
    NCG_OP_XORPD,
    NCG_OP_UCOMISD,
    NCG_OP_CVTSI2SS,
    NCG_OP_CVTTSS2SI,
    NCG_OP_CVTSI2SD,
    NCG_OP_CVTTSD2SI,
    NCG_OP_SYSCALL,
    NCG_OP_COMMENT
} NcgOpcode;

typedef struct {
    NcgOpcode op;
    NcgReg dst;
    NcgReg src;
    NcgReg base;
    int32_t disp;
    int64_t imm;
    int label_id;
    const char *sym;
    int size; 
} NcgInst;

typedef struct {
    uint8_t *data;
    size_t len;
    size_t cap;
} NcgBuf;

void ncg_buf_init(NcgBuf *b);
void ncg_buf_free(NcgBuf *b);
void ncg_buf_clear(NcgBuf *b);
void ncg_buf_reserve(NcgBuf *b, size_t need);
void ncg_buf_u8(NcgBuf *b, uint8_t v);
void ncg_buf_u32(NcgBuf *b, uint32_t v);
void ncg_buf_u64(NcgBuf *b, uint64_t v);
void ncg_buf_bytes(NcgBuf *b, const void *p, size_t n);
void ncg_buf_i32(NcgBuf *b, int32_t v);
void ncg_buf_i64(NcgBuf *b, int64_t v);

int  ncg_reg_is_extended(NcgReg r);
int  ncg_reg_code(NcgReg r);
const char *ncg_reg_name(NcgReg r);


//x86-only; prefer ncg_encode() from target.h
int ncg_x86_encode(NcgBuf *b, const NcgInst *ins);


typedef struct {
    size_t at;      
    int label_id;
    size_t from;    
} NcgPatch;

typedef struct {
    NcgPatch *items;
    int count;
    int cap;
} NcgPatchList;

//kind: 0 auto/x86-ish, 1 CALL26, 2 JUMP26, 3 ADR_PREL_PG_HI21, 4 ADD_ABS_LO12_NC, 5 PC32
typedef struct {
    size_t at;
    size_t from;
    char *sym;
    int kind;
} NcgExtReloc;

typedef struct {
    NcgExtReloc *items;
    int count;
    int cap;
} NcgExtList;

void ncg_patches_init(NcgPatchList *p);
void ncg_patches_free(NcgPatchList *p);
void ncg_patches_add(NcgPatchList *p, size_t at, int label_id, size_t from);
int  ncg_patches_apply(NcgBuf *b, NcgPatchList *p, const size_t *label_offs, int nlabels);

void ncg_ext_init(NcgExtList *e);
void ncg_ext_free(NcgExtList *e);
void ncg_ext_add(NcgExtList *e, size_t at, size_t from, const char *sym);
void ncg_ext_add_kind(NcgExtList *e, size_t at, size_t from, const char *sym, int kind);

NcgInst ncg_inst_ret(void);
NcgInst ncg_inst_mov_rr(NcgReg dst, NcgReg src);
NcgInst ncg_inst_mov_ri(NcgReg dst, int64_t imm);
NcgInst ncg_inst_add_rr(NcgReg dst, NcgReg src);
NcgInst ncg_inst_sub_ri(NcgReg dst, int64_t imm);
NcgInst ncg_inst_push(NcgReg r);
NcgInst ncg_inst_pop(NcgReg r);
NcgInst ncg_inst_label(int id);
NcgInst ncg_inst_jmp(int label_id);
NcgInst ncg_inst_jz(int label_id);

char *ncg_strdup(const char *s);

#endif
