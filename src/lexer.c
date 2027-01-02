//lexer.c

//role: source text to token stream.
//handles identifiers, numbers, strings, operators, and line tracking.
#include "compiler.h"
#include <errno.h>


typedef struct { const char *name; TokenType type; } Keyword;

static const Keyword keywords[] = {
    {"var", TOK_VAR}, {"edit", TOK_EDIT}, {"const", TOK_CONST},
    {"static", TOK_STATIC}, {"func", TOK_FUNC}, {"return", TOK_RETURN},
    {"if", TOK_IF}, {"elif", TOK_ELIF}, {"else", TOK_ELSE},
    {"while", TOK_WHILE}, {"for", TOK_FOR}, {"do", TOK_DO},
    {"switch", TOK_SWITCH}, {"case", TOK_CASE}, {"default", TOK_DEFAULT},
    {"break", TOK_BREAK}, {"continue", TOK_CONTINUE}, {"goto", TOK_GOTO},
    {"end", TOK_END}, {"struct", TOK_STRUCT}, {"enum", TOK_ENUM},
    {"array", TOK_ARRAY}, {"dict", TOK_DICT}, {"alloc", TOK_ALLOC},
    {"free", TOK_FREE}, {"realloc", TOK_REALLOC}, {"defer", TOK_DEFER},
    {"null", TOK_NULL}, {"zero", TOK_ZERO}, {"sizeof", TOK_SIZEOF}, {"typeof", TOK_TYPEOF},
    {"error", TOK_KW_ERROR}, {"import", TOK_IMPORT}, {"include", TOK_INCLUDE}, {"export", TOK_EXPORT},
    {"override", TOK_OVERRIDE}, {"typedef", TOK_TYPEDEF},
    {"and", TOK_AND}, {"or", TOK_OR}, {"not", TOK_NOT},
    {"ptr", TOK_PTR}, {"shared", TOK_SHARED}, {"gen", TOK_GEN},
    {"async", TOK_ASYNC}, {"gc", TOK_GC}, {"await", TOK_AWAIT}, {"spawn", TOK_SPAWN},
    {"yield", TOK_YIELD}, {"tier0", TOK_TIER0}, {"tier1", TOK_TIER1},
    {"tier2", TOK_TIER2}, {"unsafe", TOK_UNSAFE}, {"use", TOK_USE},
    {"capability", TOK_CAPABILITY}, {"asm", TOK_ASM},
    {"__asm__", TOK_ASM},
    {"true", TOK_TRUE}, {"false", TOK_FALSE}, {"auto", TOK_AUTO},
    {"in", TOK_IN},
    {"int", TOK_INT},
    {"i8", TOK_I8}, {"i16", TOK_I16}, {"i32", TOK_I32}, {"i64", TOK_I64},
    {"u8", TOK_U8}, {"u16", TOK_U16}, {"u32", TOK_U32}, {"u64", TOK_U64},
    {"double", TOK_DOUBLE}, {"float", TOK_FLOAT},
    {"char", TOK_CHAR}, {"bool", TOK_BOOL}, {"void", TOK_VOID},
    {"string", TOK_STRING},
    {"any", TOK_ANY}, {"voidptr", TOK_VOIDPTR},
};

static TokenType lookup_keyword(const char *s, int len) {
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++) {
        if ((int)strlen(keywords[i].name) == len &&
            memcmp(keywords[i].name, s, (size_t)len) == 0)
            return keywords[i].type;
    }
    return TOK_IDENT;
}


static bool at_end(Compiler *c) {
    return (size_t)(c->current - c->source) >= c->source_len;
}

static char peek(Compiler *c)      { return at_end(c) ? '\0' : c->current[0]; }
static char peek_next(Compiler *c) {
    return ((size_t)(c->current - c->source) + 1 >= c->source_len) ? '\0' : c->current[1];
}

static char advance(Compiler *c) {
    char ch = *c->current++;
    if (ch == '\n') { c->line++; c->col = 1; }
    else            { c->col++; }
    return ch;
}

static bool match(Compiler *c, char expected) {
    if (at_end(c) || c->current[0] != expected) return false;
    advance(c);
    return true;
}

static bool is_ident_start(char ch) { return isalpha((unsigned char)ch) || ch == '_'; }
static bool is_ident_char(char ch)  { return isalnum((unsigned char)ch) || ch == '_'; }

static Token make_token(Compiler *c, TokenType type, int line, int col) {
    Token t;
    memset(&t, 0, sizeof t);
    t.type   = type;
    t.start  = c->start;
    t.length = (int)(c->current - c->start);
    t.line   = line;
    t.col    = col;
    return t;
}

static Token error_token(Compiler *c, int line, int col, const char *fmt, const char *arg) {
    Token t = make_token(c, TOK_ERROR, line, col);
    if (arg) error_at(c, &t, fmt, arg);
    else     error_at(c, &t, "%s", fmt);
    return t;
}


static void skip_trivia(Compiler *c) {
    for (;;) {
        char ch = peek(c);
        if (at_end(c)) return;

        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            advance(c);
        } else if (ch == '/' && peek_next(c) == '/') {
            while (!at_end(c) && peek(c) != '\n') advance(c);
        } else if (ch == '/' && peek_next(c) == '*') {
            Token t;
            memset(&t, 0, sizeof t);
            t.line = c->line; t.col = c->col;
            advance(c); advance(c);
            int depth = 1;
            while (!at_end(c) && depth > 0) {
                if (peek(c) == '/' && peek_next(c) == '*')      { advance(c); advance(c); depth++; }
                else if (peek(c) == '*' && peek_next(c) == '/') { advance(c); advance(c); depth--; }
                else advance(c);
            }
            if (depth > 0) error_at(c, &t, "unterminated block comment");
        } else {
            return;
        }
    }
}


static int escape_value(char e) {
    switch (e) {
        case 'n': return '\n';  case 't': return '\t';  case 'r': return '\r';
        case '0': return '\0';  case '\\': return '\\'; case '\'': return '\'';
        case '"': return '"';   case 'a': return '\a';  case 'b': return '\b';
        case 'f': return '\f';  case 'v': return '\v';
        default:  return -1;
    }
}


static Token string_literal(Compiler *c, int line, int col) {

    const char *body = c->current;
    int bad_esc = 0;
    while (!at_end(c) && peek(c) != '"') {
        if (peek(c) == '\n')
            return error_token(c, line, col, "unterminated string literal (newline in string)", NULL);
        if (peek(c) == '\\') {
            advance(c);
            if (at_end(c)) break;
            if (escape_value(peek(c)) < 0) {
                char buf[3] = { '\\', peek(c), 0 };
                Token err = make_token(c, TOK_ERROR, c->line, c->col - 1);
                error_at(c, &err, "unknown escape sequence '%s'", buf);
                bad_esc = 1;
                advance(c);
                continue;
            }
        }
        advance(c);
    }
    if (at_end(c))
        return error_token(c, line, col, "unterminated string literal", NULL);

    const char *body_end = c->current;
    advance(c);
    if (bad_esc)
        return make_token(c, TOK_ERROR, line, col);
    Token t = make_token(c, TOK_STRING_LIT, line, col);
    t.start  = body;
    t.length = (int)(body_end - body);
    return t;
}

static Token char_literal(Compiler *c, int line, int col) {

    if (at_end(c) || peek(c) == '\n' || peek(c) == '\'')
        return error_token(c, line, col, "empty or unterminated character literal", NULL);

    char value;
    if (peek(c) == '\\') {
        advance(c);
        int v = escape_value(peek(c));
        if (v < 0)
            return error_token(c, line, col, "unknown escape sequence in character literal", NULL);
        value = (char)v;
        advance(c);
    } else {
        value = advance(c);
    }

    if (!match(c, '\'')) {
        while (!at_end(c) && peek(c) != '\'' && peek(c) != '\n') advance(c);
        match(c, '\'');
        return error_token(c, line, col, "character literal must contain exactly one character", NULL);
    }
    Token t = make_token(c, TOK_CHAR_LIT, line, col);
    t.as.char_val = value;
    return t;
}

static Token number_literal(Compiler *c, int line, int col) {

    int base = 10;
    bool is_float = false;

    if (c->start[0] == '0' && (peek(c) == 'x' || peek(c) == 'X')) {
        base = 16; advance(c);
        if (!isxdigit((unsigned char)peek(c)))
            return error_token(c, line, col, "hexadecimal literal has no digits", NULL);
        while (isxdigit((unsigned char)peek(c))) advance(c);
    } else if (c->start[0] == '0' && (peek(c) == 'b' || peek(c) == 'B')) {
        base = 2; advance(c);
        if (peek(c) != '0' && peek(c) != '1')
            return error_token(c, line, col, "binary literal has no digits", NULL);
        while (peek(c) == '0' || peek(c) == '1') advance(c);
        //0b102 -> digit out of range for base 2
        if (isdigit((unsigned char)peek(c))) {
            while (is_ident_char(peek(c))) advance(c);
            return error_token(c, line, col, "invalid digit in binary literal", NULL);
        }
    } else {
        while (isdigit((unsigned char)peek(c))) advance(c);
        if (peek(c) == '.' && isdigit((unsigned char)peek_next(c))) {
            is_float = true;
            advance(c);
            while (isdigit((unsigned char)peek(c))) advance(c);
        }
        if (peek(c) == 'e' || peek(c) == 'E') {
            char n1 = peek_next(c);
            char n2 = ((size_t)(c->current - c->source) + 2 < c->source_len) ? c->current[2] : '\0';
            if (isdigit((unsigned char)n1) ||
                ((n1 == '+' || n1 == '-') && isdigit((unsigned char)n2))) {
                is_float = true;
                advance(c);
                if (peek(c) == '+' || peek(c) == '-') advance(c);
                while (isdigit((unsigned char)peek(c))) advance(c);
            }
        }
    }

    if (is_ident_char(peek(c))) {
        while (is_ident_char(peek(c))) advance(c);
        return error_token(c, line, col, "invalid suffix on numeric literal", NULL);
    }

    int len = (int)(c->current - c->start);
    char buf[128];
    if (len >= (int)sizeof buf)
        return error_token(c, line, col, "numeric literal is too long", NULL);

    Token t;
    if (is_float) {
        memcpy(buf, c->start, (size_t)len); buf[len] = '\0';
        t = make_token(c, TOK_FLOAT_LIT, line, col);
        errno = 0;
        char *endp = NULL;
        t.as.float_val = strtod(buf, &endp);
        if (errno == ERANGE)
            return error_token(c, line, col, "floating literal is out of range", NULL);
        if (endp && endp != buf + len && *endp != '\0')
            return error_token(c, line, col, "invalid floating literal", NULL);
    } else {
        const char *digits = c->start + (base == 10 ? 0 : 2);
        int dlen = len - (base == 10 ? 0 : 2);
        memcpy(buf, digits, (size_t)dlen); buf[dlen] = '\0';
        errno = 0;
        unsigned long long v = strtoull(buf, NULL, base);
        //allow 9223372036854775808 so unary minus can form INT64_MIN

        if (errno == ERANGE || v > (unsigned long long)INT64_MAX + 1ULL)
            return error_token(c, line, col, "integer literal is too large for 64-bit int", NULL);
        t = make_token(c, TOK_INT_LIT, line, col);
        t.as.int_val = (int64_t)v; //bit-pattern OK for 2^63

    }
    return t;
}


void lexer_init(Compiler *c, const char *filename, const char *source) {
    c->filename   = filename;
    c->source     = source;
    c->source_len = strlen(source);

    if (c->source_len >= 3 &&
        (unsigned char)source[0] == 0xEF && (unsigned char)source[1] == 0xBB &&
        (unsigned char)source[2] == 0xBF) {
        c->current = source + 3;
    } else {
        c->current = source;
    }
    c->start = c->current;
    c->line  = 1;
    c->col   = 1;
    memset(&c->current_token,  0, sizeof c->current_token);
    memset(&c->previous_token, 0, sizeof c->previous_token);
}

Token lexer_next(Compiler *c) {
    skip_trivia(c);

    c->start = c->current;
    int line = c->line, col = c->col;

    if (at_end(c)) return make_token(c, TOK_EOF, line, col);

    char ch = advance(c);

    if (is_ident_start(ch)) {
        while (is_ident_char(peek(c))) advance(c);
        Token t = make_token(c, TOK_IDENT, line, col);
        t.type = lookup_keyword(t.start, t.length);

        //any case of null -> TOK_NULL so parser stays clean; moral error in semantic
        if (t.type == TOK_IDENT && t.length == 4) {
            char a = t.start[0], b = t.start[1], c0 = t.start[2], d = t.start[3];
            int looks_null =
                (a == 'n' || a == 'N') &&
                (b == 'u' || b == 'U') &&
                (c0 == 'l' || c0 == 'L') &&
                (d == 'l' || d == 'L');
            if (looks_null)
                t.type = TOK_NULL;
        }
        return t;
    }
    if (isdigit((unsigned char)ch)) return number_literal(c, line, col);

    switch (ch) {
        case '"':  return string_literal(c, line, col);
        case '\'': return char_literal(c, line, col);

        case '(': return make_token(c, TOK_LPAREN,   line, col);
        case ')': return make_token(c, TOK_RPAREN,   line, col);
        case '{': return make_token(c, TOK_LBRACE,   line, col);
        case '}': return make_token(c, TOK_RBRACE,   line, col);
        case '[': return make_token(c, TOK_LBRACKET, line, col);
        case ']': return make_token(c, TOK_RBRACKET, line, col);
        case ';': return make_token(c, TOK_SEMI,     line, col);
        case ',': return make_token(c, TOK_COMMA,    line, col);
        case ':': return make_token(c, TOK_COLON,    line, col);
        case '.': return make_token(c, TOK_DOT,      line, col);
        case '~': return make_token(c, TOK_TILDE,    line, col);
        case '?': return make_token(c, TOK_QUESTION, line, col);
        case '#': return make_token(c, TOK_HASH,     line, col);
        case '@': return make_token(c, TOK_AT,       line, col);

        case '+': return make_token(c, match(c, '+') ? TOK_INC : match(c, '=') ? TOK_PLUS_EQ  : TOK_PLUS,  line, col);
        case '-':
            if (match(c, '>')) return make_token(c, TOK_ARROW, line, col);
            return make_token(c, match(c, '-') ? TOK_DEC : match(c, '=') ? TOK_MINUS_EQ : TOK_MINUS, line, col);
        case '*': return make_token(c, match(c, '=') ? TOK_STAR_EQ    : TOK_STAR,    line, col);
        case '/': return make_token(c, match(c, '=') ? TOK_SLASH_EQ   : TOK_SLASH,   line, col);
        case '%': return make_token(c, match(c, '=') ? TOK_PERCENT_EQ : TOK_PERCENT, line, col);
        case '&':
            if (match(c, '&')) return make_token(c, TOK_AND, line, col);
            return make_token(c, match(c, '=') ? TOK_AMP_EQ : TOK_AMP, line, col);
        case '|':
            if (match(c, '|')) return make_token(c, TOK_OR, line, col);
            return make_token(c, match(c, '=') ? TOK_PIPE_EQ : TOK_PIPE, line, col);
        case '^': return make_token(c, match(c, '=') ? TOK_CARET_EQ   : TOK_CARET,   line, col);
        case '!':
            if (match(c, '=')) return make_token(c, TOK_NEQ, line, col);
            if (match(c, '!')) return make_token(c, TOK_BANG_BANG, line, col);
            return make_token(c, TOK_BANG, line, col);
        case '=': return make_token(c, match(c, '=') ? TOK_EQEQ       : TOK_EQ,      line, col);

        case '<':
            if (match(c, '<')) return make_token(c, match(c, '=') ? TOK_LSHIFT_EQ : TOK_LSHIFT, line, col);
            return make_token(c, match(c, '=') ? TOK_LTE : TOK_LT, line, col);
        case '>':
            if (match(c, '>')) return make_token(c, match(c, '=') ? TOK_RSHIFT_EQ : TOK_RSHIFT, line, col);
            return make_token(c, match(c, '=') ? TOK_GTE : TOK_GT, line, col);
    }

    char buf[8];
    if (isprint((unsigned char)ch)) snprintf(buf, sizeof buf, "%c", ch);
    else                            snprintf(buf, sizeof buf, "0x%02X", (unsigned char)ch);
    return error_token(c, line, col, "unexpected character '%s'", buf);
}


const char *token_type_name(TokenType t) {
    switch (t) {
        case TOK_EOF: return "TOK_EOF";
        case TOK_ERROR: return "TOK_ERROR";
        case TOK_IDENT: return "TOK_IDENT";
        case TOK_INT_LIT: return "TOK_INT_LIT";
        case TOK_FLOAT_LIT: return "TOK_FLOAT_LIT";
        case TOK_STRING_LIT: return "TOK_STRING_LIT";
        case TOK_CHAR_LIT: return "TOK_CHAR_LIT";
        case TOK_VAR: return "TOK_VAR";
        case TOK_EDIT: return "TOK_EDIT";
        case TOK_CONST: return "TOK_CONST";
        case TOK_STATIC: return "TOK_STATIC";
        case TOK_FUNC: return "TOK_FUNC";
        case TOK_RETURN: return "TOK_RETURN";
        case TOK_IF: return "TOK_IF";
        case TOK_ELIF: return "TOK_ELIF";
        case TOK_ELSE: return "TOK_ELSE";
        case TOK_WHILE: return "TOK_WHILE";
        case TOK_FOR: return "TOK_FOR";
        case TOK_DO: return "TOK_DO";
        case TOK_BREAK: return "TOK_BREAK";
        case TOK_CONTINUE: return "TOK_CONTINUE";
        case TOK_GOTO: return "TOK_GOTO";
        case TOK_END: return "TOK_END";
        case TOK_STRUCT: return "TOK_STRUCT";
        case TOK_ENUM: return "TOK_ENUM";
        case TOK_ARRAY: return "TOK_ARRAY";
        case TOK_DICT: return "TOK_DICT";
        case TOK_ALLOC: return "TOK_ALLOC";
        case TOK_FREE: return "TOK_FREE";
        case TOK_REALLOC: return "TOK_REALLOC";
        case TOK_DEFER: return "TOK_DEFER";
        case TOK_NULL: return "TOK_NULL";
        case TOK_ZERO: return "TOK_ZERO";
        case TOK_SIZEOF: return "TOK_SIZEOF";
        case TOK_TYPEOF: return "TOK_TYPEOF";
        case TOK_ADD: return "TOK_ADD";
        case TOK_RAND: return "TOK_RAND";
        case TOK_SYSTEM: return "TOK_SYSTEM";
        case TOK_KW_ERROR: return "TOK_KW_ERROR";
        case TOK_IMPORT: return "TOK_IMPORT";
        case TOK_INCLUDE: return "TOK_INCLUDE";
        case TOK_EXPORT: return "TOK_EXPORT";
        case TOK_OVERRIDE: return "TOK_OVERRIDE";
        case TOK_TYPEDEF: return "TOK_TYPEDEF";
        case TOK_AND: return "TOK_AND";
        case TOK_OR: return "TOK_OR";
        case TOK_NOT: return "TOK_NOT";
        case TOK_PTR: return "TOK_PTR";
        case TOK_SHARED: return "TOK_SHARED";
        case TOK_GEN: return "TOK_GEN";
        case TOK_ASYNC: return "TOK_ASYNC";
        case TOK_GC: return "TOK_GC";
        case TOK_AWAIT: return "TOK_AWAIT";
        case TOK_SPAWN: return "TOK_SPAWN";
        case TOK_YIELD: return "TOK_YIELD";
        case TOK_TIER0: return "TOK_TIER0";
        case TOK_TIER1: return "TOK_TIER1";
        case TOK_TIER2: return "TOK_TIER2";
        case TOK_UNSAFE: return "TOK_UNSAFE";
        case TOK_USE: return "TOK_USE";
        case TOK_CAPABILITY: return "TOK_CAPABILITY";
        case TOK_ASM: return "TOK_ASM";
        case TOK_TRUE: return "TOK_TRUE";
        case TOK_FALSE: return "TOK_FALSE";
        case TOK_AUTO: return "TOK_AUTO";
        case TOK_IN: return "TOK_IN";
        case TOK_SWITCH: return "TOK_SWITCH";
        case TOK_CASE: return "TOK_CASE";
        case TOK_DEFAULT: return "TOK_DEFAULT";
        case TOK_INT: return "TOK_INT";
        case TOK_I8: return "TOK_I8";
        case TOK_I16: return "TOK_I16";
        case TOK_I32: return "TOK_I32";
        case TOK_I64: return "TOK_I64";
        case TOK_U8: return "TOK_U8";
        case TOK_U16: return "TOK_U16";
        case TOK_U32: return "TOK_U32";
        case TOK_U64: return "TOK_U64";
        case TOK_DOUBLE: return "TOK_DOUBLE";
        case TOK_FLOAT: return "TOK_FLOAT";
        case TOK_CHAR: return "TOK_CHAR";
        case TOK_BOOL: return "TOK_BOOL";
        case TOK_VOID: return "TOK_VOID";
        case TOK_STRING: return "TOK_STRING";
        case TOK_ANY: return "TOK_ANY";
        case TOK_VOIDPTR: return "TOK_VOIDPTR";
        case TOK_LPAREN: return "TOK_LPAREN";
        case TOK_RPAREN: return "TOK_RPAREN";
        case TOK_LBRACE: return "TOK_LBRACE";
        case TOK_RBRACE: return "TOK_RBRACE";
        case TOK_LBRACKET: return "TOK_LBRACKET";
        case TOK_RBRACKET: return "TOK_RBRACKET";
        case TOK_SEMI: return "TOK_SEMI";
        case TOK_COMMA: return "TOK_COMMA";
        case TOK_COLON: return "TOK_COLON";
        case TOK_DOT: return "TOK_DOT";
        case TOK_ARROW: return "TOK_ARROW";
        case TOK_CARET: return "TOK_CARET";
        case TOK_AMP: return "TOK_AMP";
        case TOK_PIPE: return "TOK_PIPE";
        case TOK_CARET_BIT: return "TOK_CARET_BIT";
        case TOK_TILDE: return "TOK_TILDE";
        case TOK_BANG: return "TOK_BANG";
        case TOK_BANG_BANG: return "TOK_BANG_BANG";
        case TOK_QUESTION: return "TOK_QUESTION";
        case TOK_PLUS: return "TOK_PLUS";
        case TOK_MINUS: return "TOK_MINUS";
        case TOK_STAR: return "TOK_STAR";
        case TOK_SLASH: return "TOK_SLASH";
        case TOK_PERCENT: return "TOK_PERCENT";
        case TOK_EQ: return "TOK_EQ";
        case TOK_EQEQ: return "TOK_EQEQ";
        case TOK_NEQ: return "TOK_NEQ";
        case TOK_LT: return "TOK_LT";
        case TOK_GT: return "TOK_GT";
        case TOK_LTE: return "TOK_LTE";
        case TOK_GTE: return "TOK_GTE";
        case TOK_PLUS_EQ: return "TOK_PLUS_EQ";
        case TOK_MINUS_EQ: return "TOK_MINUS_EQ";
        case TOK_STAR_EQ: return "TOK_STAR_EQ";
        case TOK_SLASH_EQ: return "TOK_SLASH_EQ";
        case TOK_PERCENT_EQ: return "TOK_PERCENT_EQ";
        case TOK_AMP_EQ: return "TOK_AMP_EQ";
        case TOK_PIPE_EQ: return "TOK_PIPE_EQ";
        case TOK_CARET_EQ: return "TOK_CARET_EQ";
        case TOK_LSHIFT_EQ: return "TOK_LSHIFT_EQ";
        case TOK_RSHIFT_EQ: return "TOK_RSHIFT_EQ";
        case TOK_LSHIFT: return "TOK_LSHIFT";
        case TOK_RSHIFT: return "TOK_RSHIFT";
        case TOK_INC: return "TOK_INC";
        case TOK_DEC: return "TOK_DEC";
        case TOK_HASH: return "TOK_HASH";
        case TOK_AT: return "TOK_AT";
    }
    return "TOK_UNKNOWN";
}
