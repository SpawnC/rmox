//rmox_float.h
//Role: declarations for floating-point constant pool and runtime code generation.

#ifndef RMOX_FLOAT_H
#define RMOX_FLOAT_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

#define RMOX_FLOAT_POOL_MAX 4096

void float_pool_clear(void);
int float_pool_add_bits(uint32_t bits);
int float_pool_add_f32(float f);
int float_pool_add_f64(double d);
uint32_t float_pool_bits(int idx);
int float_pool_count(void);

uint32_t float_bits_from_f64(double d);
float float_from_bits(uint32_t bits);

void float_emit_rodata(FILE *out);
void float_emit_runtime(FILE *out);

bool float_is_float_type_kind(int kind);

#endif
