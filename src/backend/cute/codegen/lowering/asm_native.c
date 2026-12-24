//asm_native.c
//Restricted inline asm for -native.
//Enough for syscalls, register/memory ALU, and simple control flow.
//Not a full assembler: no macros, sections, AVX, or memory-memory ops.
#include "asm_native.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void skip_ws(const char **p) {
    while (**p && isspace((unsigned char)**p)) (*p)++;
}

static int parse_reg(const char **pp, NcgReg *out) {
    const char *p = *pp;
    skip_ws(&p);
    static const struct { const char *n; NcgReg r; } map[] = {
        {"rax", NCG_REG_RAX}, {"rcx", NCG_REG_RCX}, {"rdx", NCG_REG_RDX},
        {"rbx", NCG_REG_RBX}, {"rsp", NCG_REG_RSP}, {"rbp", NCG_REG_RBP},
        {"rsi", NCG_REG_RSI}, {"rdi", NCG_REG_RDI},
        {"r8", NCG_REG_R8}, {"r9", NCG_REG_R9}, {"r10", NCG_REG_R10},
        {"r11", NCG_REG_R11}, {"r12", NCG_REG_R12}, {"r13", NCG_REG_R13},
        {"r14", NCG_REG_R14}, {"r15", NCG_REG_R15},
        {0, 0}
    };
    for (int i = 0; map[i].n; i++) {
        size_t n = strlen(map[i].n);
        if (strncmp(p, map[i].n, n) == 0) {
            char c = p[n];
            if (!c || isspace((unsigned char)c) || c == ',' || c == ']' || c == '+') {
                *out = map[i].r;
                *pp = p + n;
                return 1;
            }
        }
    }
    return 0;
}

static int parse_imm(const char **pp, int64_t *out) {
    const char *p = *pp;
    skip_ws(&p);
    int neg = 0;
    if (*p == '-') { neg = 1; p++; }
    if (!isdigit((unsigned char)*p)) return 0;
    int64_t v = 0;
    if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        p += 2;
        while (isxdigit((unsigned char)*p)) {
            int d = isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10);
            v = (v << 4) + d;
            p++;
        }
    } else {
        while (isdigit((unsigned char)*p)) {
            v = v * 10 + (*p - '0');
            p++;
        }
    }
    *out = neg ? -v : v;
    *pp = p;
    return 1;
}

// [reg] or [reg+disp] or [reg-disp]
static int parse_mem(const char **pp, NcgReg *base, int32_t *disp) {
    const char *p = *pp;
    skip_ws(&p);
    if (*p != '[') return 0;
    p++;
    skip_ws(&p);
    if (!parse_reg(&p, base)) return 0;
    skip_ws(&p);
    *disp = 0;
    if (*p == '+' || *p == '-') {
        int sign = (*p == '-') ? -1 : 1;
        p++;
        int64_t imm = 0;
        if (!parse_imm(&p, &imm)) return 0;
        *disp = (int32_t)(sign * imm);
        skip_ws(&p);
    }
    if (*p != ']') return 0;
    p++;
    *pp = p;
    return 1;
}

static int is_ident_start(char c) {
    return isalpha((unsigned char)c) || c == '_';
}
static int is_ident(char c) {
    return isalnum((unsigned char)c) || c == '_';
}

static int parse_label_name(const char **pp, char *buf, int cap) {
    const char *p = *pp;
    skip_ws(&p);
    if (!is_ident_start(*p)) return 0;
    int n = 0;
    while (is_ident(*p) && n + 1 < cap) buf[n++] = *p++;
    buf[n] = 0;
    *pp = p;
    return n > 0;
}

typedef struct {
    char name[64];
    int id;
} AsmLab;

enum { ASM_LAB_MAX = 64 };

static int lab_get(AsmLab *labs, int *n, const char *name, int create, NcgLowerResult *out) {
    for (int i = 0; i < *n; i++)
        if (strcmp(labs[i].name, name) == 0) return labs[i].id;
    if (!create || *n >= ASM_LAB_MAX) return -1;
    int id = ++out->max_label;
    snprintf(labs[*n].name, sizeof labs[*n].name, "%s", name);
    labs[*n].id = id;
    (*n)++;
    return id;
}

static int fail(char *err, int err_sz, const char *msg) {
    if (err && err_sz > 0) snprintf(err, err_sz, "%s", msg);
    return -1;
}

static int lower_line(NcgLowerResult *out, const char *line, AsmLab *labs, int *nlab, char *err, int err_sz) {
    const char *p = line;
    skip_ws(&p);
    if (!*p || *p == ';' || *p == '#') return 0;

    // label:
    {
        const char *q = p;
        char name[64];
        if (parse_label_name(&q, name, sizeof name)) {
            skip_ws(&q);
            if (*q == ':') {
                int id = lab_get(labs, nlab, name, 1, out);
                if (id < 0) return fail(err, err_sz, "too many asm labels");
                ncg_lower_push(out, ncg_inst_label(id));
                q++;
                skip_ws(&q);
                if (!*q || *q == ';' || *q == '#') return 0;
                p = q;
            }
        }
    }

    // mnemonic
    char mnem[32];
    int mi = 0;
    while (*p && !isspace((unsigned char)*p) && mi + 1 < (int)sizeof mnem)
        mnem[mi++] = (char)tolower((unsigned char)*p++);
    mnem[mi] = 0;
    skip_ws(&p);

    NcgInst in;
    memset(&in, 0, sizeof(in));

    if (strcmp(mnem, "nop") == 0) {
        // xchg eax,eax as nop alternative: xor rax,rax would clobber - skip true nop
        // encode via COMMENT noop: use mov rax,rax
        in.op = NCG_OP_MOV_RR; in.dst = NCG_REG_RAX; in.src = NCG_REG_RAX;
        ncg_lower_push(out, in);
        return 0;
    }
    if (strcmp(mnem, "ret") == 0) {
        in.op = NCG_OP_RET; ncg_lower_push(out, in); return 0;
    }
    if (strcmp(mnem, "syscall") == 0) {
        in.op = NCG_OP_SYSCALL; ncg_lower_push(out, in); return 0;
    }
    if (strcmp(mnem, "cqo") == 0 || strcmp(mnem, "cqd") == 0) {
        in.op = NCG_OP_CQO; ncg_lower_push(out, in); return 0;
    }
    if (strcmp(mnem, "push") == 0) {
        NcgReg r; if (!parse_reg(&p, &r)) return fail(err, err_sz, "push: expected reg");
        in.op = NCG_OP_PUSH; in.dst = r; ncg_lower_push(out, in); return 0;
    }
    if (strcmp(mnem, "pop") == 0) {
        NcgReg r; if (!parse_reg(&p, &r)) return fail(err, err_sz, "pop: expected reg");
        in.op = NCG_OP_POP; in.dst = r; ncg_lower_push(out, in); return 0;
    }

    // jcc / jmp label
    if (mnem[0] == 'j') {
        char lab[64];
        if (!parse_label_name(&p, lab, sizeof lab))
            return fail(err, err_sz, "jump: expected label");
        int id = lab_get(labs, nlab, lab, 1, out);
        if (id < 0) return fail(err, err_sz, "too many asm labels");
        NcgOpcode op = NCG_OP_JMP_REL;
        if (strcmp(mnem, "jmp") == 0) op = NCG_OP_JMP_REL;
        else if (strcmp(mnem, "je") == 0 || strcmp(mnem, "jz") == 0) op = NCG_OP_JE_REL;
        else if (strcmp(mnem, "jne") == 0 || strcmp(mnem, "jnz") == 0) op = NCG_OP_JNE_REL;
        else if (strcmp(mnem, "jl") == 0) op = NCG_OP_JL_REL;
        else if (strcmp(mnem, "jle") == 0) op = NCG_OP_JLE_REL;
        else if (strcmp(mnem, "jg") == 0) op = NCG_OP_JG_REL;
        else if (strcmp(mnem, "jge") == 0) op = NCG_OP_JGE_REL;
        else if (strcmp(mnem, "jb") == 0) op = NCG_OP_JB_REL;
        else if (strcmp(mnem, "jbe") == 0) op = NCG_OP_JBE_REL;
        else if (strcmp(mnem, "ja") == 0) op = NCG_OP_JA_REL;
        else if (strcmp(mnem, "jae") == 0) op = NCG_OP_JAE_REL;
        else return fail(err, err_sz, "unsupported jump mnemonic");
        in.op = op; in.label_id = id;
        ncg_lower_push(out, in);
        return 0;
    }

    if (strcmp(mnem, "call") == 0) {
        NcgReg r;
        if (parse_reg(&p, &r)) {
            in.op = NCG_OP_CALL_R; in.dst = r; ncg_lower_push(out, in); return 0;
        }
        return fail(err, err_sz, "call: only call reg supported in -native asm");
    }

    if (strcmp(mnem, "idiv") == 0) {
        NcgReg r; if (!parse_reg(&p, &r)) return fail(err, err_sz, "idiv: expected reg");
        in.op = NCG_OP_IDIV; in.dst = r; ncg_lower_push(out, in); return 0;
    }
    if (strcmp(mnem, "neg") == 0 || strcmp(mnem, "not") == 0) {
        NcgReg r; if (!parse_reg(&p, &r)) return fail(err, err_sz, "unary: expected reg");
        in.op = (strcmp(mnem, "neg") == 0) ? NCG_OP_NEG : NCG_OP_NOT;
        in.dst = r; ncg_lower_push(out, in); return 0;
    }

    // two-operand: mov/add/sub/...
    if (strcmp(mnem, "mov") == 0 || strcmp(mnem, "add") == 0 || strcmp(mnem, "sub") == 0 ||
        strcmp(mnem, "and") == 0 || strcmp(mnem, "or") == 0 || strcmp(mnem, "xor") == 0 ||
        strcmp(mnem, "cmp") == 0 || strcmp(mnem, "imul") == 0 || strcmp(mnem, "test") == 0 ||
        strcmp(mnem, "lea") == 0 || strcmp(mnem, "shl") == 0 || strcmp(mnem, "sar") == 0) {

        // dest: reg or mem
        NcgReg dreg = 0, sreg = 0;
        int32_t ddisp = 0;
        int dest_mem = 0;
        if (parse_reg(&p, &dreg)) {
            dest_mem = 0;
        } else if (parse_mem(&p, &dreg, &ddisp)) {
            dest_mem = 1;
        } else {
            return fail(err, err_sz, "expected dest reg or [reg+disp]");
        }
        skip_ws(&p);
        if (*p != ',') return fail(err, err_sz, "expected comma");
        p++;
        skip_ws(&p);

        // src
        int64_t imm = 0;
        int32_t sdisp = 0;
        int src_imm = 0, src_mem = 0;
        if (parse_reg(&p, &sreg)) {
            src_imm = 0; src_mem = 0;
        } else if (parse_imm(&p, &imm)) {
            src_imm = 1;
        } else if (parse_mem(&p, &sreg, &sdisp)) {
            src_mem = 1;
        } else {
            return fail(err, err_sz, "expected src reg, imm, or [reg+disp]");
        }

        if (strcmp(mnem, "mov") == 0) {
            if (!dest_mem && !src_mem && !src_imm) {
                in.op = NCG_OP_MOV_RR; in.dst = dreg; in.src = sreg;
            } else if (!dest_mem && src_imm) {
                in.op = NCG_OP_MOV_RI; in.dst = dreg; in.imm = imm;
            } else if (!dest_mem && src_mem) {
                in.op = NCG_OP_MOV_RM; in.dst = dreg; in.base = sreg; in.disp = sdisp;
            } else if (dest_mem && !src_mem && !src_imm) {
                in.op = NCG_OP_MOV_MR; in.src = sreg; in.base = dreg; in.disp = ddisp;
            } else {
                return fail(err, err_sz, "mov form not supported in -native asm");
            }
            ncg_lower_push(out, in);
            return 0;
        }
        if (strcmp(mnem, "lea") == 0) {
            if (dest_mem || !src_mem)
                return fail(err, err_sz, "lea needs lea reg, [reg+disp]");
            in.op = NCG_OP_LEA; in.dst = dreg; in.base = sreg; in.disp = sdisp;
            ncg_lower_push(out, in);
            return 0;
        }
        if (strcmp(mnem, "shl") == 0 || strcmp(mnem, "sar") == 0) {
            if (dest_mem || !src_imm)
                return fail(err, err_sz, "shl/sar need reg, imm");
            in.op = (strcmp(mnem, "shl") == 0) ? NCG_OP_SHL_RI : NCG_OP_SAR_RI;
            in.dst = dreg; in.imm = imm;
            ncg_lower_push(out, in);
            return 0;
        }
        // alu
        if (dest_mem || src_mem)
            return fail(err, err_sz, "alu mem forms not supported; use reg,reg or reg,imm");
        if (src_imm) {
            if (strcmp(mnem, "add") == 0) { in.op = NCG_OP_ADD_RI; in.dst = dreg; in.imm = imm; }
            else if (strcmp(mnem, "sub") == 0) { in.op = NCG_OP_SUB_RI; in.dst = dreg; in.imm = imm; }
            else if (strcmp(mnem, "cmp") == 0) { in.op = NCG_OP_CMP_RI; in.dst = dreg; in.imm = imm; }
            else return fail(err, err_sz, "imm form only for add/sub/cmp");
        } else {
            if (strcmp(mnem, "add") == 0) in.op = NCG_OP_ADD_RR;
            else if (strcmp(mnem, "sub") == 0) in.op = NCG_OP_SUB_RR;
            else if (strcmp(mnem, "and") == 0) in.op = NCG_OP_AND_RR;
            else if (strcmp(mnem, "or") == 0) in.op = NCG_OP_OR_RR;
            else if (strcmp(mnem, "xor") == 0) in.op = NCG_OP_XOR_RR;
            else if (strcmp(mnem, "cmp") == 0) in.op = NCG_OP_CMP_RR;
            else if (strcmp(mnem, "imul") == 0) in.op = NCG_OP_IMUL_RR;
            else if (strcmp(mnem, "test") == 0) in.op = NCG_OP_TEST_RR;
            else return fail(err, err_sz, "unsupported alu");
            in.dst = dreg; in.src = sreg;
        }
        ncg_lower_push(out, in);
        return 0;
    }

    return fail(err, err_sz, "unsupported asm mnemonic in -native");
}

//
//reject anything after the expected operands, otherwise text is silently lost.
//a ';' starts a comment.
//
static int check_operands(const char *line) {
    const char *p = line;
    skip_ws(&p);
    if (!*p || *p == ';') return 0;
    char mnem[16];
    int mi = 0;
    while (*p && !isspace((unsigned char)*p) && *p != ';' && mi < 15)
        mnem[mi++] = (char)tolower((unsigned char)*p++);
    mnem[mi] = 0;
    //label definitions are parsed by lower_line
    if (mi > 0 && mnem[mi - 1] == ':') return 0;
    int want = 2;
    if (!strcmp(mnem, "nop") || !strcmp(mnem, "ret") || !strcmp(mnem, "syscall") ||
        !strcmp(mnem, "cqo") || !strcmp(mnem, "cqd"))
        want = 0;
    else if (mnem[0] == 'j' || !strcmp(mnem, "push") || !strcmp(mnem, "pop") ||
             !strcmp(mnem, "call") || !strcmp(mnem, "idiv") ||
             !strcmp(mnem, "neg") || !strcmp(mnem, "not"))
        want = 1;
    int count = 0, depth = 0, in_tok = 0, gap = 0;
    for (; *p && *p != ';'; p++) {
        if (*p == '[') depth++;
        if (*p == ']') depth--;
        if (*p == ',' && depth == 0) {
            in_tok = gap = 0;
        } else if (isspace((unsigned char)*p)) {
            if (in_tok && depth == 0) gap = 1;
        } else {
            if (gap && depth == 0) return -1;
            if (!in_tok) { in_tok = 1; count++; }
        }
    }
    return count == want ? 0 : -1;
}

//lines end at a real newline or at a literal backslash n from a string literal
int ncg_inline_asm_lower(NcgLowerResult *out, const char *text, char *err, int err_sz) {
    if (!out || !text) return fail(err, err_sz, "null asm");
    AsmLab labs[ASM_LAB_MAX];
    int nlab = 0;
    char line[512];
    const char *p = text;
    while (*p) {
        int n = 0;
        while (*p && *p != '\n' && !(p[0] == '\\' && p[1] == 'n') && n + 1 < (int)sizeof line)
            line[n++] = *p++;
        line[n] = 0;
        if (*p == '\n') p++;
        else if (p[0] == '\\' && p[1] == 'n') p += 2;
        if (check_operands(line) != 0)
            return fail(err, err_sz, "bad operand list (one instruction per line)");
        char *semi = strchr(line, ';');
        if (semi) *semi = 0;
        if (lower_line(out, line, labs, &nlab, err, err_sz) != 0)
            return -1;
    }
    return 0;
}
