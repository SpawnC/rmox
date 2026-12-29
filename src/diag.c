//diag.c
//source caret + error/warn/moral diagnostics for the frontend.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "compiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>

static void print_source_caret(Compiler *c, int line, int col) {
    if (!c || !c->source || line <= 0) return;
    const char *s = c->source;
    int ln = 1;
    while (*s && ln < line) {
        if (*s == '\n') ln++;
        s++;
    }
    if (ln != line) return;
    const char *start = s;
    while (*s && *s != '\n') s++;
    int len = (int)(s - start);
    if (len > 120) len = 120;
    fprintf(stderr, "  %4d | %.*s\n", line, len, start);
    fprintf(stderr, "       | ");
    int cpos = col > 0 ? col - 1 : 0;
    if (cpos > len) cpos = len;
    for (int i = 0; i < cpos; i++)
        fputc(start[i] == '\t' ? '\t' : ' ', stderr);
    fprintf(stderr, "^\n");
}

void error_at(Compiler *c, Token *tok, const char *fmt, ...) {
    int line = tok ? tok->line : 0, col = tok ? tok->col : 0;
    fprintf(stderr, "%s:%d:%d: error: ",
            c->filename ? c->filename : "<source>", line, col);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    print_source_caret(c, line, col);
    c->error_count++;
    c->had_error = true;
}

void error_at_node(Compiler *c, AstNode *node, const char *fmt, ...) {
    int line = node ? node->line : 0, col = node ? node->col : 0;
    fprintf(stderr, "%s:%d:%d: error: ",
            c->filename ? c->filename : "<source>", line, col);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    print_source_caret(c, line, col);
    c->error_count++;
    c->had_error = true;
}

void diag_error(Compiler *c, AstNode *node, const char *code, const char *fmt, ...) {
    int line = node ? node->line : 0, col = node ? node->col : 0;
    const char *file = (node && node->source_file) ? node->source_file
                     : (c->filename ? c->filename : "<source>");
    fprintf(stderr, "%s:%d:%d: error (%s): ",
            file, line, col,
            code ? code : "r?");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    print_source_caret(c, line, col);
    c->error_count++;
    c->had_error = true;
}

void diag_warn(Compiler *c, AstNode *node, const char *code, const char *fmt, ...) {
    int line = node ? node->line : 0, col = node ? node->col : 0;
    const char *file = (node && node->source_file) ? node->source_file
                     : (c->filename ? c->filename : "<source>");
    fprintf(stderr, "%s:%d:%d: warning (%s): ",
            file, line, col,
            code ? code : "r?");
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

void diag_moral(Compiler *c, AstNode *node, const char *code, const char *msg) {
    int line = node ? node->line : 0, col = node ? node->col : 0;
    const char *file = (node && node->source_file) ? node->source_file
                     : (c->filename ? c->filename : "<source>");
    fprintf(stderr, "%s:%d:%d: moral error (%s): %s\n",
            file, line, col,
            code ? code : "r5",
            msg ? msg : "okah.");
    print_source_caret(c, line, col);
    if (c) {
        c->error_count++;
        c->had_error = true;
    }
}

