//peephole.c
//local rewrites on the ncginst stream before encode.
#include "../../include/cute/machine.h"

static int is_noop(const NcgInst *a) {
    if (a->op == NCG_OP_MOV_RR) return a->dst == a->src;
    if (a->op == NCG_OP_ADD_RI || a->op == NCG_OP_SUB_RI) return a->imm == 0;
    if (a->op == NCG_OP_SHL_RI || a->op == NCG_OP_SAR_RI) return a->imm == 0;
    if (a->op == NCG_OP_XOR_RR) return a->dst == a->src; //xor r,r zeros - keep (smaller than mov)
    return 0;
}

static int is_alu_rr(NcgOpcode op) {
    return op == NCG_OP_ADD_RR || op == NCG_OP_SUB_RR || op == NCG_OP_IMUL_RR ||
           op == NCG_OP_AND_RR || op == NCG_OP_OR_RR || op == NCG_OP_XOR_RR;
}

int ncg_peep_run(NcgInst *insts, int n) {
    if (!insts || n <= 0) return n;
    int w = 0;
    for (int i = 0; i < n; i++) {
        NcgInst cur = insts[i];

        //drop pure no-ops (except xor r,r which is a zeroing idiom - keep)
        if (cur.op != NCG_OP_XOR_RR && is_noop(&cur))
            continue;

        //jump/branch to the immediately following label
        if ((cur.op == NCG_OP_JMP_REL ||
             cur.op == NCG_OP_JZ_REL || cur.op == NCG_OP_JNZ_REL ||
             cur.op == NCG_OP_JE_REL || cur.op == NCG_OP_JNE_REL ||
             cur.op == NCG_OP_JL_REL || cur.op == NCG_OP_JLE_REL ||
             cur.op == NCG_OP_JG_REL || cur.op == NCG_OP_JGE_REL ||
             cur.op == NCG_OP_JB_REL || cur.op == NCG_OP_JBE_REL ||
             cur.op == NCG_OP_JA_REL || cur.op == NCG_OP_JAE_REL) &&
            i + 1 < n &&
            insts[i + 1].op == NCG_OP_LABEL &&
            insts[i + 1].label_id == cur.label_id) {
            //unconditional jmp to next: drop; conditional: still needed for fall-through? drop jmp only
            if (cur.op == NCG_OP_JMP_REL)
                continue;
        }

        //jmp L; ...label L  already handled. jmp L; jmp L -> one jmp
        if (cur.op == NCG_OP_JMP_REL && w > 0 && insts[w - 1].op == NCG_OP_JMP_REL)
            continue;

        //code after unconditional jmp until a label is unreachable
        if (w > 0 && insts[w - 1].op == NCG_OP_JMP_REL &&
            cur.op != NCG_OP_LABEL && cur.op != NCG_OP_COMMENT && cur.op != NCG_OP_NONE)
            continue;

        //mov a,b ; mov a,b  or mov a,b ; mov b,a (swap pair no-op on second if same)
        if (cur.op == NCG_OP_MOV_RR && w > 0 && insts[w - 1].op == NCG_OP_MOV_RR) {
            const NcgInst *p = &insts[w - 1];
            if (p->dst == cur.dst && p->src == cur.src)
                continue;
            if (p->dst == cur.src && p->src == cur.dst)
                continue;
        }

        //mov a, imm ; mov a, imm (same) - keep last only
        if (cur.op == NCG_OP_MOV_RI && w > 0 && insts[w - 1].op == NCG_OP_MOV_RI &&
            insts[w - 1].dst == cur.dst) {
            insts[w - 1] = cur;
            continue;
        }

        //add/sub imm cancelled by following opposite on same reg
        if (w > 0 &&
            ((insts[w - 1].op == NCG_OP_ADD_RI && cur.op == NCG_OP_SUB_RI) ||
             (insts[w - 1].op == NCG_OP_SUB_RI && cur.op == NCG_OP_ADD_RI)) &&
            insts[w - 1].dst == cur.dst &&
            insts[w - 1].imm == cur.imm) {
            w--;
            continue;
        }

        //mov a, b ; alu a, a  with same src redundant patterns left alone

        //test r,r after mov is fine; drop test r,r if followed by nothing using flags - skip (needs more analysis)

        //push r ; pop r
        if (cur.op == NCG_OP_POP && w > 0 && insts[w - 1].op == NCG_OP_PUSH &&
            insts[w - 1].src == cur.dst) {
            w--;
            continue;
        }

        //label; label same id - keep one
        if (cur.op == NCG_OP_LABEL && w > 0 && insts[w - 1].op == NCG_OP_LABEL &&
            insts[w - 1].label_id == cur.label_id)
            continue;
        //imul r, r with same reg is square - leave
        (void)is_alu_rr;

        insts[w++] = cur;
    }
    return w;
}
