//rmox_float.c
#include "rmox_float.h"
#include "compiler.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t pool[RMOX_FLOAT_POOL_MAX];
static int pool_n = 0;

static uint32_t bits_of_f32(float f) {
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
}

void float_pool_clear(void) {
    pool_n = 0;
}

uint32_t float_bits_from_f64(double d) {
    return bits_of_f32((float)d);
}

float float_from_bits(uint32_t bits) {
    float f = 0.0f;
    memcpy(&f, &bits, sizeof(f));
    return f;
}

int float_pool_add_bits(uint32_t bits) {
    for (int i = 0; i < pool_n; i++) {
        if (pool[i] == bits) return i;
    }
    if (pool_n >= RMOX_FLOAT_POOL_MAX) {
        // Returning a valid-looking index here would silently emit wrong code.
        fprintf(stderr, "rmoxc: float constant pool overflow (max %d)\n",
                RMOX_FLOAT_POOL_MAX);
        exit(1);
    }
    pool[pool_n] = bits;
    return pool_n++;
}

int float_pool_add_f32(float f) {
    return float_pool_add_bits(bits_of_f32(f));
}

int float_pool_add_f64(double d) {
    return float_pool_add_bits(float_bits_from_f64(d));
}

uint32_t float_pool_bits(int idx) {
    if (idx < 0 || idx >= pool_n) return 0;
    return pool[idx];
}

int float_pool_count(void) {
    return pool_n;
}

void float_emit_rodata(FILE *out) {
    if (pool_n <= 0) return;
    fputs("\nsection .rodata\nalign 4\n; --- float constant pool ---\n", out);
    for (int i = 0; i < pool_n; i++) {
        fprintf(out, "__rmox_fconst_%d: dd 0x%08x\n", i, (unsigned)pool[i]);
    }
}

static const char PRINT_FLOAT_ASM[] =
    "\n"
    "section .rodata\n"
    "__rmox_f_ninf: db '-inf'\n"
    "__rmox_f_pinf: db 'inf'\n"
    "__rmox_f_nan:  db 'nan'\n"
    "section .text\n"
    "\n"
    "; ---- print_float (IEEE754 single, bits in edi) ----\n"
    "print_float:\n"
    "    push rbp\n"
    "    mov rbp, rsp\n"
    "    push rbx\n"
    "    push r12\n"
    "    push r13\n"
    "    sub rsp, 48\n"
    "    lea r10, [rsp + 48]\n"
    "    mov eax, edi\n"
    "    ; NaN / Inf checks via exponent bits\n"
    "    mov ebx, eax\n"
    "    and ebx, 0x7f800000\n"
    "    cmp ebx, 0x7f800000\n"
    "    jne .pf_finite\n"
    "    test eax, 0x007fffff\n"
    "    jnz .pf_nan\n"
    "    test eax, 0x80000000\n"
    "    jz .pf_pinf\n"
    "    lea rsi, [rel __rmox_f_ninf]\n"
    "    mov edx, 4\n"
    "    jmp .pf_msg\n"
    ".pf_pinf:\n"
    "    lea rsi, [rel __rmox_f_pinf]\n"
    "    mov edx, 3\n"
    "    jmp .pf_msg\n"
    ".pf_nan:\n"
    "    lea rsi, [rel __rmox_f_nan]\n"
    "    mov edx, 3\n"
    ".pf_msg:\n"
    "    mov eax, 1\n"
    "    mov edi, 1\n"
    "    syscall\n"
    "    jmp .pf_done\n"
    ".pf_finite:\n"
    "    ; sign -> r12, then take |x|\n"
    "    xor r12d, r12d\n"
    "    test eax, 0x80000000\n"
    "    jz .pf_pos\n"
    "    mov r12d, 1\n"
    "    and eax, 0x7fffffff\n"
    ".pf_pos:\n"
    "    ; |x| >= 2^63 does not fit cvttss2si r64 -> print \"big\"\n"
    "    cmp eax, 0x5f000000\n"
    "    jae .pf_big\n"
    "    movd xmm0, eax\n"
    "    ; integer part\n"
    "    cvttss2si r13, xmm0\n"
    "    ; frac = x - (float)int   (exact)\n"
    "    pxor xmm1, xmm1\n"
    "    cvtsi2ss xmm1, r13\n"
    "    subss xmm0, xmm1\n"
    "    ; frac * 1e6 in double, rounded to nearest\n"
    "    cvtss2sd xmm0, xmm0\n"
    "    mov rax, 0x412e848000000000\n"
    "    movq xmm1, rax\n"
    "    mulsd xmm0, xmm1\n"
    "    cvtsd2si rbx, xmm0\n"
    "    cmp rbx, 1000000\n"
    "    jl .pf_build\n"
    "    xor ebx, ebx\n"
    "    inc r13\n"
    ".pf_build:\n"
    "    mov rsi, r10\n"
    "    mov rcx, 6\n"
    "    mov r8, rbx\n"
    "    mov r9, 10\n"
    ".pf_frac_loop:\n"
    "    xor edx, edx\n"
    "    mov rax, r8\n"
    "    div r9\n"
    "    mov r8, rax\n"
    "    add dl, '0'\n"
    "    dec rsi\n"
    "    mov [rsi], dl\n"
    "    dec rcx\n"
    "    jnz .pf_frac_loop\n"
    "    dec rsi\n"
    "    mov byte [rsi], '.'\n"
    "    ; integer digits from r13\n"
    "    mov rax, r13\n"
    "    test rax, rax\n"
    "    jnz .pf_int_loop\n"
    "    dec rsi\n"
    "    mov byte [rsi], '0'\n"
    "    jmp .pf_sign\n"
    ".pf_int_loop:\n"
    "    xor edx, edx\n"
    "    div r9\n"
    "    add dl, '0'\n"
    "    dec rsi\n"
    "    mov [rsi], dl\n"
    "    test rax, rax\n"
    "    jnz .pf_int_loop\n"
    "    jmp .pf_sign\n"
    ".pf_big:\n"
    "    mov rsi, r10\n"
    "    mov byte [rsi - 1], 'g'\n"
    "    mov byte [rsi - 2], 'i'\n"
    "    mov byte [rsi - 3], 'b'\n"
    "    sub rsi, 3\n"
    ".pf_sign:\n"
    "    test r12, r12\n"
    "    jz .pf_write\n"
    "    dec rsi\n"
    "    mov byte [rsi], '-'\n"
    ".pf_write:\n"
    "    mov eax, 1\n"
    "    mov edi, 1\n"
    "    mov rdx, r10\n"
    "    sub rdx, rsi\n"
    "    syscall\n"
    ".pf_done:\n"
    "    add rsp, 48\n"
    "    pop r13\n"
    "    pop r12\n"
    "    pop rbx\n"
    "    pop rbp\n"
    "    ret\n";

void float_emit_runtime(FILE *out) {
    fputs(PRINT_FLOAT_ASM, out);
}

bool float_is_float_type_kind(int kind) {
    return kind == TYPE_FLOAT || kind == TYPE_DOUBLE;
}
