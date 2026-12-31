//compiler.h
#ifndef RMOX_COMPILER_H
#define RMOX_COMPILER_H

//glibc: expose POSIX (fork/waitpid/…) under -std=c11 without -D on the command line
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <ctype.h>
#include <stdarg.h>

#define RMOX_VERSION_MAJOR 2
#define RMOX_VERSION_MINOR 7
#define RMOX_VERSION_STRING "2.7"


typedef enum {

    TOK_EOF = 0,
    TOK_ERROR,
    TOK_IDENT,
    TOK_INT_LIT,
    TOK_FLOAT_LIT,
    TOK_STRING_LIT,
    TOK_CHAR_LIT,


    TOK_VAR,
    TOK_EDIT,
    TOK_CONST,
    TOK_STATIC,
    TOK_FUNC,
    TOK_RETURN,
    TOK_IF,
    TOK_ELIF,
    TOK_ELSE,
    TOK_WHILE,
    TOK_FOR,
    TOK_DO,
    TOK_BREAK,
    TOK_CONTINUE,
    TOK_GOTO,
    TOK_END,
    TOK_STRUCT,
    TOK_ENUM,
    TOK_ARRAY,
    TOK_DICT,
    TOK_ALLOC,
    TOK_FREE,
    TOK_REALLOC,
    TOK_DEFER,
    TOK_NULL,
    TOK_ZERO,
    TOK_SIZEOF,
    TOK_TYPEOF,
    TOK_ADD,
    TOK_RAND,
    TOK_SYSTEM,
    TOK_KW_ERROR,
    TOK_IMPORT,
    TOK_INCLUDE,
    TOK_EXPORT,
    TOK_OVERRIDE,
    TOK_TYPEDEF,
    TOK_AND,
    TOK_OR,
    TOK_NOT,
    TOK_PTR,
    TOK_SHARED,
    TOK_GEN,
    TOK_ASYNC,
    TOK_GC,
    TOK_AWAIT,
    TOK_SPAWN,
    TOK_YIELD,
    TOK_TIER0,
    TOK_TIER1,
    TOK_TIER2,
    TOK_UNSAFE,
    TOK_USE,
    TOK_CAPABILITY,
    TOK_ASM,
    TOK_TRUE,
    TOK_FALSE,
    TOK_AUTO,
    TOK_IN,
    TOK_SWITCH,
    TOK_CASE,
    TOK_DEFAULT,


    TOK_INT,
    TOK_I8, TOK_I16, TOK_I32, TOK_I64,
    TOK_U8, TOK_U16, TOK_U32, TOK_U64,
    TOK_DOUBLE,
    TOK_FLOAT,
    TOK_CHAR,
    TOK_BOOL,
    TOK_VOID,
    TOK_STRING,
    TOK_ANY,
    TOK_VOIDPTR,


    TOK_LPAREN,
    TOK_RPAREN,
    TOK_LBRACE,
    TOK_RBRACE,
    TOK_LBRACKET,
    TOK_RBRACKET,
    TOK_SEMI,
    TOK_COMMA,
    TOK_COLON,
    TOK_DOT,
    TOK_ARROW,
    TOK_CARET,
    TOK_AMP,
    TOK_PIPE,
    TOK_CARET_BIT,
    TOK_TILDE,
    TOK_BANG,
    TOK_BANG_BANG,
    TOK_QUESTION,

    TOK_PLUS,
    TOK_MINUS,
    TOK_STAR,
    TOK_SLASH,
    TOK_PERCENT,

    TOK_EQ,
    TOK_EQEQ,
    TOK_NEQ,
    TOK_LT,
    TOK_GT,
    TOK_LTE,
    TOK_GTE,

    TOK_PLUS_EQ,
    TOK_MINUS_EQ,
    TOK_STAR_EQ,
    TOK_SLASH_EQ,
    TOK_PERCENT_EQ,
    TOK_AMP_EQ,
    TOK_PIPE_EQ,
    TOK_CARET_EQ,
    TOK_LSHIFT_EQ,
    TOK_RSHIFT_EQ,

    TOK_LSHIFT,
    TOK_RSHIFT,
    TOK_INC,
    TOK_DEC,

    TOK_HASH,
    TOK_AT,
} TokenType;

typedef struct {
    TokenType type;
    const char *start;
    int length;
    int line;
    int col;


    union {
        int64_t int_val;
        double  float_val;
        char    char_val;

    } as;
} Token;


typedef enum {
    TYPE_VOID,
    TYPE_INT,
    TYPE_DOUBLE,
    TYPE_FLOAT,
    TYPE_CHAR,
    TYPE_BOOL,
    TYPE_STRING,
    TYPE_PTR,
    TYPE_ARRAY,
    TYPE_STRUCT,
    TYPE_ENUM,
    TYPE_DICT,
    TYPE_FUNC,
    TYPE_AUTO,
    TYPE_ERROR,
} TypeKind;

typedef struct Type Type;
typedef struct StructField StructField;
typedef struct EnumVariant EnumVariant;

struct Type {
    TypeKind kind;
    int width;       //bits for integer kinds: 8/16/32/64; 0 means default (64 for int)
    int is_unsigned; //1 = u8..u64
    Type *base;
    int array_size;
    Type *key_type;
    Type *val_type;


    const char *name;
    StructField *fields;
    EnumVariant *variants;
    int field_count;
    int variant_count;


    Type **param_types;
    int param_count;
    Type *return_type;
};

struct StructField {
    const char *name;
    Type *type;
    int offset;
};

struct EnumVariant {
    const char *name;
    int32_t value;
};


typedef enum {

    AST_INT_LIT,
    AST_FLOAT_LIT,
    AST_STRING_LIT,
    AST_CHAR_LIT,
    AST_BOOL_LIT,
    AST_NULL,
    AST_IDENT,
    AST_BINARY,
    AST_UNARY,
    AST_CALL,
    AST_INDEX,
    AST_MEMBER,
    AST_DEREF,
    AST_ADDR,
    AST_CAST,
    AST_SIZEOF,
    AST_TYPEOF,
    AST_ARRAY_LIT,
    AST_STRUCT_LIT,
    AST_DICT_LIT,


    AST_EXPR_STMT,
    AST_VAR_DECL,
    AST_CONST_DECL,
    AST_ASSIGN,
    AST_BLOCK,
    AST_IF,
    AST_WHILE,
    AST_FOR,
    AST_FOR_IN,
    AST_SWITCH,
    AST_CASE,
    AST_DEFAULT,
    AST_RETURN,
    AST_BREAK,
    AST_CONTINUE,
    AST_GOTO,
    AST_LABEL,
    AST_DEFER,
    AST_ASM,


    AST_THROW,
    AST_OR_HANDLER,


    AST_YIELD,
    AST_SPAWN,
    AST_AWAIT,


    AST_UNSAFE_BLOCK,
    AST_CAPABILITY_USE,


    AST_FUNC_DECL,
    AST_STRUCT_DECL,
    AST_ENUM_DECL,
    AST_TYPEDEF,
    AST_IMPORT,
    AST_EXPORT,
    AST_MACRO_OVERRIDE,
} AstKind;

typedef struct AstNode AstNode;

struct AstNode {
    AstKind kind;
    int line;
    int col;
    Type *type;
    const char *source_file; //originating file (imports)


    union {

        int64_t int_val;
        double  float_val;
        char    char_val;
        bool    bool_val;
        char   *str_val;


        char   *name;


        struct {
            TokenType op;
            AstNode *left;
            AstNode *right;
        } binary;


        struct {
            AstNode *callee;
            AstNode **args;
            int arg_count;
        } call;


        struct {
            AstNode *object;
            AstNode *index;
            char *member;
            int field_offset;
            int field_index;
        } access;


        struct {
            char *name;
            Type *decl_type;
            AstNode *init;
            bool is_const;
            bool is_static;
            bool is_edit;
        } var_decl;


        struct {
            AstNode *target;
            AstNode *value;
            TokenType op;
        } assign;


        struct {
            AstNode **stmts;
            int stmt_count;
        } block;


        struct {
            AstNode *cond;
            AstNode *then_body;
            AstNode *else_body;
        } if_stmt;


        struct {
            AstNode *cond;
            AstNode *body;
        } while_stmt;


        struct {
            AstNode *init;
            AstNode *cond;
            AstNode *step;
            AstNode *body;
        } for_stmt;


        struct {
            char *var_name;
            Type *var_type;
            AstNode *iterable;
            AstNode *body;
        } for_in;


        struct {
            AstNode *cond;
            AstNode **cases;
            int case_count;
            AstNode *default_body;
        } switch_stmt;


        struct {
            AstNode *value;
            AstNode *body;
        } case_stmt;


        AstNode *ret_expr;


        char *label_name;


        AstNode *defer_stmt;


        struct {
            char *code;
            bool is_block;
        } asm_stmt;


        struct {
            char *name;
            Type *return_type;
            char **param_names;
            Type **param_types;
            int param_count;
            AstNode *body;
            bool is_gen;
            bool is_async;
            bool is_gc;
            bool is_export;
            int  tier;
        } func;


        struct {
            char *name;
            StructField *fields;
            int field_count;
        } struct_decl;


        struct {
            char *name;
            EnumVariant *variants;
            int variant_count;
        } enum_decl;


        struct {
            char *path;
            int angled; //1 = include <...>
        } import;
    } as;
};


typedef enum {
    SYM_VAR,
    SYM_CONST,
    SYM_FUNC,
    SYM_STRUCT,
    SYM_ENUM,
    SYM_TYPEDEF,
    SYM_LABEL,
} SymbolKind;

typedef struct Symbol {
    SymbolKind kind;
    char *name;
    Type *type;
    AstNode *node;
    int scope_depth;
    bool is_exported;
    bool is_used;
    char *ir_name; //set when the name was already used in this function
    struct Symbol *next;
} Symbol;

#define SYMBOL_TABLE_SIZE 256

typedef struct {
    Symbol *buckets[SYMBOL_TABLE_SIZE];
    int depth;
} SymbolTable;


#define RMOX_ARENA_BLOCK (256 * 1024)

typedef struct {
    char   *blocks[64];
    size_t  used[64];
    int     nblocks;
} Arena;

void  arena_init(Arena *a);
void *arena_alloc(Arena *a, size_t size);
char *arena_strndup(Arena *a, const char *s, size_t n);
void  arena_reset(Arena *a);


typedef struct {

    const char *filename;
    const char *source;
    size_t source_len;


    const char *current;
    const char *start;
    int line;
    int col;
    Token current_token;
    Token previous_token;


    AstNode *ast_root;
    int error_count;


    SymbolTable symbols;
    Type *current_func_return;
    bool had_error;
    int unsafe_depth;
    int current_tier;
    unsigned capabilities;


    Arena ast_arena;


    FILE *out;
} Compiler;


void        lexer_init(Compiler *c, const char *filename, const char *source);
Token       lexer_next(Compiler *c);
const char *token_type_name(TokenType t);


AstNode    *parse_program(Compiler *c);
void        free_ast(AstNode *node);
void        compiler_free_ast(Compiler *c);


bool        check_names(Compiler *c, AstNode *program);


bool        semantic_analyze(Compiler *c, AstNode *program);
Type       *type_new(TypeKind kind);
bool        type_equal(Type *a, Type *b);
const char *type_name(Type *t);


bool        ir_compile(Compiler *c, AstNode *program, const char *out_path);


void error_at(Compiler *c, Token *tok, const char *fmt, ...);
void error_at_node(Compiler *c, AstNode *node, const char *fmt, ...);
void diag_error(Compiler *c, AstNode *node, const char *code, const char *fmt, ...);
void diag_warn(Compiler *c, AstNode *node, const char *code, const char *fmt, ...);
void diag_moral(Compiler *c, AstNode *node, const char *code, const char *msg);


char *strndup_own(const char *s, size_t n);
void *xmalloc(size_t size);
char *read_file(const char *path);
void *xrealloc(void *ptr, size_t size);


#endif
