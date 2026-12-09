//rmox_float.c
#include "rmox_float.h"
#include "compiler.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t pool[RMOX_FLOAT_POOL_MAX];
static int pool_n = 0;

void float_pool_clear(void) {
    pool_n = 0;
}

uint32_t float_bits_from_f64(double d) {
    float f = (float)d;
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return bits;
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
        fprintf(stderr, "rmoxc: float constant pool overflow (max %d)\n", RMOX_FLOAT_POOL_MAX);
        return -1;
    }
    pool[pool_n] = bits;
    return pool_n++;
}

int float_pool_add_f32(float f) {
    uint32_t bits = 0;
    memcpy(&bits, &f, sizeof(bits));
    return float_pool_add_bits(bits);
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
        // always emit nan/inf message strings (print_float references them)
    fprintf(out, "__rmox_f_nan: db \"nan\"\n");
    fprintf(out, "__rmox_f_pinf: db \"inf\"\n");
    fprintf(out, "__rmox_f_ninf: db \"-inf\"\n");
    if (pool_n <= 0) return;
    fprintf(out, "\n; --- float constant pool ---\n");
    for (int i = 0; i < pool_n; i++) {
        fprintf(out, "__rmox_fconst_%d: dd 0x%08x\n", i, (unsigned)pool[i]);
    }
}

void float_emit_runtime(FILE *out) {
    fprintf(out, "\n");
    fprintf(out, "; ---- print_float (IEEE754 single, bits in rdi) ----\n");
    fprintf(out, "print_float:\n");
    fprintf(out, "    push rbp\n");
    fprintf(out, "    mov rbp, rsp\n");
    fprintf(out, "    push rbx\n");
    fprintf(out, "    push r12\n");
    fprintf(out, "    push r13\n");
    fprintf(out, "    sub rsp, 64\n");
    fprintf(out, "    mov eax, edi\n");
    fprintf(out, "    movd xmm0, eax\n");
    fprintf(out, "    ; NaN / Inf checks via exponent bits\n");
    fprintf(out, "    mov ebx, eax\n");
    fprintf(out, "    and ebx, 0x7f800000\n");
    fprintf(out, "    cmp ebx, 0x7f800000\n");
    fprintf(out, "    jne .pf_finite\n");
    fprintf(out, "    test eax, 0x007fffff\n");
    fprintf(out, "    jnz .pf_nan\n");
    fprintf(out, "    ; Inf\n");
    fprintf(out, "    test eax, 0x80000000\n");
    fprintf(out, "    jz .pf_pinf\n");
    fprintf(out, "    lea rsi, [rel __rmox_f_ninf]\n");
    fprintf(out, "    mov rdx, 4\n");
    fprintf(out, "    jmp .pf_msg\n");
    fprintf(out, ".pf_pinf:\n");
    fprintf(out, "    lea rsi, [rel __rmox_f_pinf]\n");
    fprintf(out, "    mov rdx, 3\n");
    fprintf(out, "    jmp .pf_msg\n");
    fprintf(out, ".pf_nan:\n");
    fprintf(out, "    lea rsi, [rel __rmox_f_nan]\n");
    fprintf(out, "    mov rdx, 3\n");
    fprintf(out, ".pf_msg:\n");
    fprintf(out, "    mov rax, 1\n");
    fprintf(out, "    mov rdi, 1\n");
    fprintf(out, "    syscall\n");
    fprintf(out, "    jmp .pf_done\n");
    fprintf(out, ".pf_finite:\n");
    fprintf(out, "    ; sign\n");
    fprintf(out, "    mov r12, 0\n");
    fprintf(out, "    test eax, 0x80000000\n");
    fprintf(out, "    jz .pf_pos\n");
    fprintf(out, "    mov r12, 1\n");
    fprintf(out, "    and eax, 0x7fffffff\n");
    fprintf(out, "    movd xmm0, eax\n");
    fprintf(out, ".pf_pos:\n");
    fprintf(out, "    ; integer part\n");
    fprintf(out, "    cvttss2si r13, xmm0\n");
    fprintf(out, "    ; frac = x - (float)int\n");
    fprintf(out, "    cvtsi2ss xmm1, r13\n");
    fprintf(out, "    subss xmm0, xmm1\n");
    fprintf(out, "    ; scale frac * 1e6 for 6 digits\n");
    fprintf(out, "    mov eax, 0x49742400\n");
    fprintf(out, "    movd xmm1, eax\n");
    fprintf(out, "    mulss xmm0, xmm1\n");
    fprintf(out, "    cvttss2si rbx, xmm0\n");
    fprintf(out, "    ; clamp negative frac rounding artifacts\n");
    fprintf(out, "    test rbx, rbx\n");
    fprintf(out, "    jns .pf_frac_ok\n");
    fprintf(out, "    xor rbx, rbx\n");
    fprintf(out, ".pf_frac_ok:\n");
    fprintf(out, "    cmp rbx, 1000000\n");
    fprintf(out, "    jl .pf_build\n");
    fprintf(out, "    mov rbx, 0\n");
    fprintf(out, "    inc r13\n");
    fprintf(out, ".pf_build:\n");
    fprintf(out, "    ; build string at [rbp-64]\n");
    fprintf(out, "    lea rsi, [rbp - 4]\n");
    fprintf(out, "    mov byte [rsi], 0\n");
    fprintf(out, "    ; six fractional digits\n");
    fprintf(out, "    mov rcx, 6\n");
    fprintf(out, "    mov r8, rbx\n");
    fprintf(out, "    mov r9, 10\n");
    fprintf(out, ".pf_frac_loop:\n");
    fprintf(out, "    xor rdx, rdx\n");
    fprintf(out, "    mov rax, r8\n");
    fprintf(out, "    div r9\n");
    fprintf(out, "    mov r8, rax\n");
    fprintf(out, "    add dl, '0'\n");
    fprintf(out, "    dec rsi\n");
    fprintf(out, "    mov [rsi], dl\n");
    fprintf(out, "    dec rcx\n");
    fprintf(out, "    jnz .pf_frac_loop\n");
    fprintf(out, "    dec rsi\n");
    fprintf(out, "    mov byte [rsi], '.'\n");
    fprintf(out, "    ; integer digits from r13\n");
    fprintf(out, "    mov rax, r13\n");
    fprintf(out, "    test rax, rax\n");
    fprintf(out, "    jnz .pf_int_loop\n");
    fprintf(out, "    dec rsi\n");
    fprintf(out, "    mov byte [rsi], '0'\n");
    fprintf(out, "    jmp .pf_sign\n");
    fprintf(out, ".pf_int_loop:\n");
    fprintf(out, "    xor rdx, rdx\n");
    fprintf(out, "    div r9\n");
    fprintf(out, "    add dl, '0'\n");
    fprintf(out, "    dec rsi\n");
    fprintf(out, "    mov [rsi], dl\n");
    fprintf(out, "    test rax, rax\n");
    fprintf(out, "    jnz .pf_int_loop\n");
    fprintf(out, ".pf_sign:\n");
    fprintf(out, "    test r12, r12\n");
    fprintf(out, "    jz .pf_write\n");
    fprintf(out, "    dec rsi\n");
    fprintf(out, "    mov byte [rsi], '-'\n");
    fprintf(out, ".pf_write:\n");
    fprintf(out, "    mov rax, 1\n");
    fprintf(out, "    mov rdi, 1\n");
    fprintf(out, "    lea rdx, [rbp - 4]\n");
    fprintf(out, "    sub rdx, rsi\n");
    fprintf(out, "    syscall\n");
    fprintf(out, ".pf_done:\n");
    fprintf(out, "    add rsp, 64\n");
    fprintf(out, "    pop r13\n");
    fprintf(out, "    pop r12\n");
    fprintf(out, "    pop rbx\n");
    fprintf(out, "    mov rsp, rbp\n");
    fprintf(out, "    pop rbp\n");
    fprintf(out, "    ret\n");
}

bool float_is_float_type_kind(int kind) {
    return kind == TYPE_FLOAT || kind == TYPE_DOUBLE;
}
