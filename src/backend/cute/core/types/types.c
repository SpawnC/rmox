//types.c
#include <stddef.h>
#include <string.h>

typedef enum {
    NCG_TY_VOID = 0,
    NCG_TY_I8,
    NCG_TY_I16,
    NCG_TY_I32,
    NCG_TY_I64,
    NCG_TY_F32,
    NCG_TY_F64,
    NCG_TY_PTR,
    NCG_TY_STRUCT,
    NCG_TY_ARRAY
} NcgTypeKind;

typedef struct NcgType {
    NcgTypeKind kind;
    size_t size;
    size_t align;
    int is_signed;
} NcgType;

static const NcgType k_void = { NCG_TY_VOID, 0, 1, 0 };
static const NcgType k_i8   = { NCG_TY_I8, 1, 1, 1 };
static const NcgType k_i16  = { NCG_TY_I16, 2, 2, 1 };
static const NcgType k_i32  = { NCG_TY_I32, 4, 4, 1 };
static const NcgType k_i64  = { NCG_TY_I64, 8, 8, 1 };
static const NcgType k_f32  = { NCG_TY_F32, 4, 4, 0 };
static const NcgType k_f64  = { NCG_TY_F64, 8, 8, 0 };
static const NcgType k_ptr  = { NCG_TY_PTR, 8, 8, 0 };

const NcgType *ncg_type_void(void) { return &k_void; }
const NcgType *ncg_type_i8(void) { return &k_i8; }
const NcgType *ncg_type_i16(void) { return &k_i16; }
const NcgType *ncg_type_i32(void) { return &k_i32; }
const NcgType *ncg_type_i64(void) { return &k_i64; }
const NcgType *ncg_type_f32(void) { return &k_f32; }
const NcgType *ncg_type_f64(void) { return &k_f64; }
const NcgType *ncg_type_ptr(void) { return &k_ptr; }

int ncg_type_is_int(const NcgType *t) {
    return t && (t->kind == NCG_TY_I8 || t->kind == NCG_TY_I16 ||
                 t->kind == NCG_TY_I32 || t->kind == NCG_TY_I64);
}

int ncg_type_is_float(const NcgType *t) {
    return t && (t->kind == NCG_TY_F32 || t->kind == NCG_TY_F64);
}
