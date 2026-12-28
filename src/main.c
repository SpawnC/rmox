//main.c

//role: compiler driver.
//parses flags, runs frontend+IR, then native codegen only.
//expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#include "compiler.h"
#include "backend/cute/include/cute/target.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <sys/wait.h>


void *xmalloc(size_t size) {
    void *p = malloc(size);
    if (!p) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}

void *xrealloc(void *ptr, size_t size) {
    void *p = realloc(ptr, size);
    if (!p && size) {
        fprintf(stderr, "out of memory\n");
        exit(1);
    }
    return p;
}

char *strndup_own(const char *s, size_t n) {
    char *p = xmalloc(n + 1);
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void arena_init(Arena *a) {
    if (!a) return;
    memset(a, 0, sizeof(*a));
}

void *arena_alloc(Arena *a, size_t size) {
    if (!a) return xmalloc(size);
    if (size == 0) size = 1;
    size = (size + 7u) & ~((size_t)7u);
    if (a->nblocks == 0 || a->used[a->nblocks - 1] + size > RMOX_ARENA_BLOCK) {
        if (a->nblocks >= 64) {
            fprintf(stderr, "rmoxc: arena exhausted\n");
            exit(1);
        }
        size_t blk = size > RMOX_ARENA_BLOCK ? size : (size_t)RMOX_ARENA_BLOCK;
        a->blocks[a->nblocks] = xmalloc(blk);
        a->used[a->nblocks] = 0;
        a->nblocks++;
        if (blk > (size_t)RMOX_ARENA_BLOCK) {
            a->used[a->nblocks - 1] = blk;
            return a->blocks[a->nblocks - 1];
        }
    }
    int b = a->nblocks - 1;
    void *p = a->blocks[b] + a->used[b];
    a->used[b] += size;
    return p;
}

char *arena_strndup(Arena *a, const char *s, size_t n) {
    char *p = arena_alloc(a, n + 1);
    if (s && n) memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

void arena_reset(Arena *a) {
    if (!a) return;
    for (int i = 0; i < a->nblocks; i++) {
        free(a->blocks[i]);
        a->blocks[i] = NULL;
        a->used[i] = 0;
    }
    a->nblocks = 0;
}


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


static char *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "error: cannot open source file '%s'\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        fprintf(stderr, "error: cannot seek source file '%s'\n", path);
        return NULL;
    }
    long size = ftell(f);
    if (size < 0) {
        fclose(f);
        fprintf(stderr, "error: cannot tell size of '%s'\n", path);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = xmalloc((size_t)size + 1);
    size_t nread = fread(buf, 1, (size_t)size, f);
    fclose(f);
    if (nread != (size_t)size) {
        free(buf);
        return NULL;
    }
    buf[size] = '\0';
    return buf;
}

static void usage(const char *prog) {
    fprintf(stderr,
        "rMox compiler (rmoxc) %s - native codegen\n"
        "Usage: %s [options] <file.rmx>\n"
        "\n"
        "Options:\n"
        "  -o <file>     output binary (default: a.out)\n"
        "  -c            object file only (.o, no link)\n"
        "  -run          compile, link, and run\n"
        "  -target <isa> x86_64 (default) or aarch64\n"
        "  -v, --version print version and exit\n"
        "  --verbose     extra progress messages\n"
        "  --help        show this help\n"
        "\n"
        "Pipeline: parse -> check -> semantic -> IR -> native ELF -> gcc link\n"
        "Targets: -target x86_64 | aarch64\n",
        RMOX_VERSION_STRING, prog);
}



static int ends_with(const char *s, const char *suf) {
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && strcmp(s + ls - lf, suf) == 0;
}




#define MAX_IMPORTED 512
static char *imported_files[MAX_IMPORTED];
static int imported_count = 0;
static int need_stdio = 0;
static const char *g_argv0 = NULL;
static const char *find_repo_root(const char *argv0);

static int already_imported(const char *path) {
    for (int i = 0; i < imported_count; i++) {
        if (imported_files[i] && strcmp(imported_files[i], path) == 0)
            return 1;
    }
    return 0;
}

static void mark_imported(const char *path) {
    if (!path) return;
    if (imported_count >= MAX_IMPORTED) {
        fprintf(stderr, "rmoxc: warning: import tracking limit (%d) reached\n", MAX_IMPORTED);
        return;
    }
    imported_files[imported_count++] = strndup_own(path, strlen(path));
}


static char *path_dirname(const char *path, char *buf, size_t buflen) {
    if (!path || !buf || buflen < 2) return NULL;
    size_t n = strlen(path);
    while (n > 0 && path[n - 1] != '/') n--;
    if (n == 0) {
        snprintf(buf, buflen, ".");
        return buf;
    }
    if (n >= buflen) n = buflen - 1;
    memcpy(buf, path, n);
    buf[n] = '\0';

    while (n > 1 && buf[n - 1] == '/') { buf[--n] = '\0'; }
    return buf;
}


static void strip_quotes(char *s) {
    if (!s || !*s) return;
    size_t n = strlen(s);
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') {
        memmove(s, s + 1, n - 2);
        s[n - 2] = '\0';
    }
}


static void path_join(char *out, size_t outlen, const char *dir, const char *rel) {
    if (rel && rel[0] == '/') {
        snprintf(out, outlen, "%s", rel);
        return;
    }
    snprintf(out, outlen, "%s/%s", dir ? dir : ".", rel ? rel : "");
}


static int resolve_imports_in(Compiler *host, AstNode *program, const char *from_file);

static AstNode *parse_file_as_program(Compiler *host, const char *path) {
    char *src = read_file(path);
    if (!src) return NULL;

    Compiler sub;
    memset(&sub, 0, sizeof sub);

    sub.error_count = host->error_count;
    sub.had_error = host->had_error;

    lexer_init(&sub, path, src);
    AstNode *prog = parse_program(&sub);
    host->error_count = sub.error_count;
    host->had_error = sub.had_error;


    (void)src;
    return prog;
}

static void prepend_decl(AstNode *program, AstNode *decl) {
    if (!program || program->kind != AST_BLOCK || !decl) return;
    int n = program->as.block.stmt_count;
    program->as.block.stmts = xrealloc(program->as.block.stmts, sizeof(AstNode*) * (n + 1));
    memmove(program->as.block.stmts + 1, program->as.block.stmts, sizeof(AstNode*) * (size_t)n);
    program->as.block.stmts[0] = decl;
    program->as.block.stmt_count = n + 1;
}

static int resolve_imports_in(Compiler *host, AstNode *program, const char *from_file) {
    if (!program || program->kind != AST_BLOCK) return 1;

    char dir[512];
    path_dirname(from_file, dir, sizeof dir);


    //snapshot import nodes first - prepend_decl shifts indices.

    AstNode *import_nodes[512];
    int n_imports = 0;
    for (int i = 0; i < program->as.block.stmt_count && n_imports < 512; i++) {
        AstNode *d = program->as.block.stmts[i];
        if (d && d->kind == AST_IMPORT)
            import_nodes[n_imports++] = d;
    }
    for (int ii = 0; ii < n_imports; ii++) {
        AstNode *d = import_nodes[ii];
        if (!d || d->kind != AST_IMPORT) continue;
        if (!d->as.import.path) {
            diag_error(host, d, "r1", "import without path");
            continue;
        }

        char rel[512];
        snprintf(rel, sizeof rel, "%s", d->as.import.path);
        strip_quotes(rel);


        //bare name: try .rmh then .rmx (include headers and modules)
        int bare = (!strchr(rel, '.') && !strchr(rel, '/'));
        int angled = d->as.import.angled;

        char candidates[64][1024];
        int nc = 0;

        //include <stdio> searches stdlibc / RMOX_INCLUDE, not the local file dir first
        if (angled) {
            char base[512];
            snprintf(base, sizeof base, "%s", rel);
            //strip optional .rmh
            char *dot = strrchr(base, '.');
            if (dot && (strcmp(dot, ".rmh") == 0 || strcmp(dot, ".rmx") == 0))
                *dot = 0;
            if (strcmp(base, "stdio") == 0 || strcmp(rel, "stdio.rmh") == 0)
                need_stdio = 1;

            const char *inc = getenv("RMOX_INCLUDE");
            if (inc && inc[0]) {
                char buf[2048];
                snprintf(buf, sizeof buf, "%s", inc);
                char *p = buf;
                while (p && *p && nc < 50) {
                    char *colon = strchr(p, ':');
                    if (colon) *colon = 0;
                    if (p[0]) {
                        path_join(candidates[nc++], sizeof candidates[0], p, rel);
                        char h[600];
                        snprintf(h, sizeof h, "%s.rmh", base);
                        path_join(candidates[nc++], sizeof candidates[0], p, h);
                    }
                    p = colon ? colon + 1 : NULL;
                }
            }
            //repo root next to rmoxc binary (works outside cwd)
            {
                const char *root = find_repo_root(g_argv0);
                if (root && root[0] && nc < 50) {
                    char h[600];
                    snprintf(h, sizeof h, "%s.rmh", base);
                    snprintf(candidates[nc++], sizeof candidates[0], "%s/src/stdlibc/%s", root, rel);
                    snprintf(candidates[nc++], sizeof candidates[0], "%s/src/stdlibc/%s", root, h);
                    snprintf(candidates[nc++], sizeof candidates[0], "%s/stdlibc/%s", root, h);
                }
            }
            //cwd stdlibc (when compiling inside the tree)
            path_join(candidates[nc++], sizeof candidates[0], "src/stdlibc", rel);
            {
                char h[600];
                snprintf(h, sizeof h, "%s.rmh", base);
                path_join(candidates[nc++], sizeof candidates[0], "src/stdlibc", h);
                snprintf(candidates[nc++], sizeof candidates[0], "src/stdlibc/%s", h);
            }
            path_join(candidates[nc++], sizeof candidates[0], "stdlibc", rel);
            {
                char h[600];
                snprintf(h, sizeof h, "%s.rmh", base);
                path_join(candidates[nc++], sizeof candidates[0], "stdlibc", h);
            }
            //system-style prefixes
            {
                char h[600];
                snprintf(h, sizeof h, "%s.rmh", base);
                snprintf(candidates[nc++], sizeof candidates[0], "/usr/local/include/rmox/%s", h);
                snprintf(candidates[nc++], sizeof candidates[0], "/usr/include/rmox/%s", h);
            }
            //next to importer as last resort
            path_join(candidates[nc++], sizeof candidates[0], dir, rel);
        }

        if (!angled)
            path_join(candidates[nc++], sizeof candidates[0], dir, rel);
        if (bare && nc < 56) {
            char h[600], x[600];
            snprintf(h, sizeof h, "%s.rmh", rel);
            snprintf(x, sizeof x, "%s.rmx", rel);
            path_join(candidates[nc++], sizeof candidates[0], dir, h);
            path_join(candidates[nc++], sizeof candidates[0], dir, x);
            snprintf(candidates[nc++], sizeof candidates[0], "%s", h);
            snprintf(candidates[nc++], sizeof candidates[0], "%s", x);
            path_join(candidates[nc++], sizeof candidates[0], "lib", h);
            path_join(candidates[nc++], sizeof candidates[0], "lib", x);
        }
        {
            const char *rpath = getenv("RMOX_PATH");
            if (rpath && rpath[0]) {
                char buf[2048];
                snprintf(buf, sizeof buf, "%s", rpath);
                char *p = buf;
                while (p && *p && nc < 60) {
                    char *colon = strchr(p, ':');
                    if (colon) *colon = '\0';
                    if (p[0])
                        path_join(candidates[nc++], sizeof candidates[0], p, rel);
                    p = colon ? colon + 1 : NULL;
                }
            }
        }
        snprintf(candidates[nc++], sizeof candidates[0], "%s", rel);
        path_join(candidates[nc++], sizeof candidates[0], "examples", rel);
        path_join(candidates[nc++], sizeof candidates[0], "lib", rel);
        {
            char libdir[600];
            snprintf(libdir, sizeof libdir, "%s/lib", dir);
            path_join(candidates[nc++], sizeof candidates[0], libdir, rel);
        }
        //package paths: deps/ next to the importer and cwd.
        //import "util" tries deps/util.rmx, deps/util/src/main.rmx, etc.
        path_join(candidates[nc++], sizeof candidates[0], "deps", rel);
        {
            char depdir[600];
            snprintf(depdir, sizeof depdir, "%s/deps", dir);
            path_join(candidates[nc++], sizeof candidates[0], depdir, rel);
        }
        {
            //strip .rmx for package-dir layout
            char base[512];
            snprintf(base, sizeof base, "%s", rel);
            char *dot = strrchr(base, '.');
            if (dot && strcmp(dot, ".rmx") == 0) *dot = 0;
            char pkg[700];
            snprintf(pkg, sizeof pkg, "deps/%s/src/main.rmx", base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
            snprintf(pkg, sizeof pkg, "%s/deps/%s/src/main.rmx", dir, base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
            snprintf(pkg, sizeof pkg, "deps/%s/%s.rmx", base, base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
            snprintf(pkg, sizeof pkg, "deps/%s/%s.rmh", base, base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
            snprintf(pkg, sizeof pkg, "lib/%s.rmh", base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
            snprintf(pkg, sizeof pkg, "%s/lib/%s.rmh", dir, base);
            if (nc < 60) snprintf(candidates[nc++], sizeof candidates[0], "%s", pkg);
        }
        {
            //rMOX_DEPS=path:path like RMOX_PATH
            const char *dpath = getenv("RMOX_DEPS");
            if (dpath && dpath[0]) {
                char buf[2048];
                snprintf(buf, sizeof buf, "%s", dpath);
                char *p = buf;
                while (p && *p && nc < 60) {
                    char *colon = strchr(p, ':');
                    if (colon) *colon = '\0';
                    if (p[0])
                        path_join(candidates[nc++], sizeof candidates[0], p, rel);
                    p = colon ? colon + 1 : NULL;
                }
            }
        }
        //paths listed in local rmox.toml [deps] path = "..."
        {
            FILE *tf = fopen("rmox.toml", "r");
            if (!tf) {
                char tpath[600];
                snprintf(tpath, sizeof tpath, "%s/rmox.toml", dir);
                tf = fopen(tpath, "r");
            }
            if (tf) {
                char line[512];
                while (fgets(line, sizeof line, tf) && nc < 60) {
                    char *pk = strstr(line, "path");
                    if (!pk) continue;
                    char *eq = strchr(pk, '=');
                    if (!eq) continue;
                    eq++;
                    while (*eq == ' ' || *eq == '\t') eq++;
                    if (*eq == '"' || *eq == '\'') eq++;
                    char val[400];
                    size_t vi = 0;
                    while (*eq && *eq != '"' && *eq != '\'' && *eq != '\n' && *eq != ' ' && vi + 1 < sizeof val)
                        val[vi++] = *eq++;
                    val[vi] = 0;
                    if (val[0])
                        path_join(candidates[nc++], sizeof candidates[0], val, rel);
                }
                fclose(tf);
            }
        }

        char full[1024];
        full[0] = '\0';
        AstNode *imported = NULL;
        for (int ci = 0; ci < nc; ci++) {
            if (already_imported(candidates[ci])) {
                snprintf(full, sizeof full, "%s", candidates[ci]);
                imported = NULL;
                break;
            }
            FILE *probe = fopen(candidates[ci], "rb");
            if (!probe) continue;
            fclose(probe);
            snprintf(full, sizeof full, "%s", candidates[ci]);
            imported = parse_file_as_program(host, full);
            if (imported) break;
        }

        if (full[0] && already_imported(full) && !imported) {
            continue;
        }
        if (!imported || !full[0]) {
            if (angled)
                diag_error(host, d, "r1",
                    "cannot import <%s> (searched RMOX_INCLUDE, src/stdlibc/, stdlibc/)", rel);
            else
                diag_error(host, d, "r1",
                    "cannot import '%s' (searched next to file, RMOX_PATH, ., examples/, lib/)", rel);
            continue;
        }
        mark_imported(full);

        if (!resolve_imports_in(host, imported, full))
            return 0;

        if (imported->kind == AST_BLOCK) {
            int has_export = 0;
            for (int j = 0; j < imported->as.block.stmt_count; j++) {
                AstNode *id = imported->as.block.stmts[j];
                if (id && id->kind == AST_FUNC_DECL && id->as.func.is_export)
                    has_export = 1;
            }
            for (int j = imported->as.block.stmt_count - 1; j >= 0; j--) {
                AstNode *id = imported->as.block.stmts[j];
                if (!id) continue;
                if (id->kind == AST_IMPORT) continue;
                
                if (has_export && id->kind == AST_FUNC_DECL && !id->as.func.is_export)
                    continue;
                prepend_decl(program, id);
            }
        }
    }
    return 1;
}

static char g_native_rt_path[1024];
static char g_repo_root[1024];

//directory that contains src/stdlibc (repo root or install prefix)
static const char *find_repo_root(const char *argv0) {
    if (g_repo_root[0]) return g_repo_root;
#ifdef RMOX_SRC_ROOT
    //baked-in build tree (works when rmoxc is copied outside the repo)
    if (access(RMOX_SRC_ROOT "/src/stdlibc/stdio.rmh", R_OK) == 0) {
        snprintf(g_repo_root, sizeof g_repo_root, "%s", RMOX_SRC_ROOT);
        return g_repo_root;
    }
#endif
    //cwd
    if (access("src/stdlibc/stdio.rmh", R_OK) == 0) {
        if (realpath(".", g_repo_root)) return g_repo_root;
        snprintf(g_repo_root, sizeof g_repo_root, ".");
        return g_repo_root;
    }
    //next to binary: <bindir>/ or <bindir>/..
    char self[700];
    ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
    if (n > 0) {
        self[n] = 0;
        char *slash = strrchr(self, '/');
        if (slash) {
            *slash = 0;
            snprintf(g_repo_root, sizeof g_repo_root, "%s", self);
            char probe[1100];
            snprintf(probe, sizeof probe, "%s/src/stdlibc/stdio.rmh", g_repo_root);
            if (access(probe, R_OK) == 0) return g_repo_root;
            snprintf(g_repo_root, sizeof g_repo_root, "%s/..", self);
            snprintf(probe, sizeof probe, "%s/src/stdlibc/stdio.rmh", g_repo_root);
            if (access(probe, R_OK) == 0) {
                {
                    char abs[1024];
                    if (realpath(g_repo_root, abs)) {
                        snprintf(g_repo_root, sizeof g_repo_root, "%s", abs);
                    }
                    return g_repo_root;
                }
            }
        }
    }
    if (argv0) {
        char dir[512];
        snprintf(dir, sizeof dir, "%s", argv0);
        char *slash = strrchr(dir, '/');
        if (slash) {
            *slash = 0;
            snprintf(g_repo_root, sizeof g_repo_root, "%s", dir);
            char probe[1100];
            snprintf(probe, sizeof probe, "%s/src/stdlibc/stdio.rmh", g_repo_root);
            if (access(probe, R_OK) == 0) return g_repo_root;
            snprintf(g_repo_root, sizeof g_repo_root, "%s/..", dir);
            snprintf(probe, sizeof probe, "%s/src/stdlibc/stdio.rmh", g_repo_root);
            if (access(probe, R_OK) == 0) {
                char abs[1024];
                if (realpath(g_repo_root, abs))
                    snprintf(g_repo_root, sizeof g_repo_root, "%s", abs);
                return g_repo_root;
            }
        }
    }
    g_repo_root[0] = 0;
    return NULL;
}

static const char *find_native_rt(const char *argv0) {
    const char *env = getenv("RMOX_RT");
    if (env && access(env, R_OK) == 0) return env;
#ifdef RMOX_SRC_ROOT
    snprintf(g_native_rt_path, sizeof g_native_rt_path,
             "%s/src/backend/cute/runtime/rmox_rt.c", RMOX_SRC_ROOT);
    if (access(g_native_rt_path, R_OK) == 0) return g_native_rt_path;
#endif
    {
        char self[700];
        ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1);
        if (n > 0) {
            self[n] = 0;
            char *slash = strrchr(self, '/');
            if (slash) {
                *slash = 0;
                snprintf(g_native_rt_path, sizeof g_native_rt_path,
                         "%s/src/backend/cute/runtime/rmox_rt.c", self);
                if (access(g_native_rt_path, R_OK) == 0) return g_native_rt_path;
                snprintf(g_native_rt_path, sizeof g_native_rt_path,
                         "%s/../src/backend/cute/runtime/rmox_rt.c", self);
                if (access(g_native_rt_path, R_OK) == 0) return g_native_rt_path;
            }
        }
    }
    static const char *rel[] = {
        "src/backend/cute/runtime/rmox_rt.c",
        "backend/cute/runtime/rmox_rt.c",
        "runtime/rmox_rt.c",
        NULL
    };
    for (int i = 0; rel[i]; i++) {
        if (access(rel[i], R_OK) == 0) {
            if (realpath(rel[i], g_native_rt_path))
                return g_native_rt_path;
            return rel[i];
        }
    }
    if (argv0) {
        char dir[512];
        snprintf(dir, sizeof dir, "%s", argv0);
        char *slash = strrchr(dir, '/');
        if (slash) {
            *slash = 0;
            snprintf(g_native_rt_path, sizeof g_native_rt_path,
                     "%s/../src/backend/cute/runtime/rmox_rt.c", dir);
            if (access(g_native_rt_path, R_OK) == 0) return g_native_rt_path;
            snprintf(g_native_rt_path, sizeof g_native_rt_path,
                     "%s/src/backend/cute/runtime/rmox_rt.c", dir);
            if (access(g_native_rt_path, R_OK) == 0) return g_native_rt_path;
        }
    }
    return "src/backend/cute/runtime/rmox_rt.c";
}


static int command_exists(const char *name) {
    char cmd[512];
    snprintf(cmd, sizeof cmd, "command -v %s >/dev/null 2>&1", name);
    return system(cmd) == 0;
}

//pick host or cross C compiler for the final link step
static const char *pick_link_cc(const char *target_name) {
    if (target_name && strcmp(target_name, "aarch64") == 0) {
        //only real cross toolchains. bare clang --target without a sysroot
        //pulls host headers and fails on bits/libc-header-start.h.
        static const char *cands[] = {
            "aarch64-linux-gnu-gcc",
            "aarch64-unknown-linux-gnu-gcc",
            "aarch64-linux-gnu-clang",
            NULL
        };
        for (int i = 0; cands[i]; i++) {
            if (command_exists(cands[i])) return cands[i];
        }
        return NULL;
    }
    return "gcc";
}

int main(int argc, char **argv) {
    const char *input = NULL;
    const char *output = NULL;
    int verbose = 0;
    int obj_only = 0;
    int do_run = 0;
    const char *target_name = "x86_64";
    g_argv0 = argv[0];

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output = argv[++i];
        } else if (strcmp(argv[i], "-S") == 0) {
            fprintf(stderr, "rmoxc: unknown option -S (use -c for object files)\n");
            return 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            obj_only = 1;
        } else if (strcmp(argv[i], "-run") == 0) {
            do_run = 1;
        } else if (strcmp(argv[i], "-native") == 0) {
            //always on; kept for old scripts
        } else if (strcmp(argv[i], "-nasm") == 0) {
            fprintf(stderr, "rmoxc: unknown option -nasm\n");
            return 1;
        } else if (strcmp(argv[i], "-target") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "rmoxc: -target needs x86_64 or aarch64\n");
                return 1;
            }
            target_name = argv[++i];
            if (strcmp(target_name, "aarch64") != 0 && strcmp(target_name, "arm64") != 0 &&
                strcmp(target_name, "x86_64") != 0 && strcmp(target_name, "x64") != 0) {
                fprintf(stderr, "rmoxc: unknown target '%s'\n", target_name);
                return 1;
            }
            if (strcmp(target_name, "arm64") == 0) target_name = "aarch64";
            if (strcmp(target_name, "x64") == 0) target_name = "x86_64";
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("rmoxc %s (native only, deps, rmh)\n", RMOX_VERSION_STRING);
            return 0;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--verbose") == 0) {
            verbose = 1;
        } else if (argv[i][0] != '-') {
            input = argv[i];
        } else {
            fprintf(stderr, "unknown option %s\n", argv[i]);
            usage(argv[0]);
            return 1;
        }
    }

    if (!input) {
        usage(argv[0]);
        return 1;
    }

    if (!output) {
        if (obj_only) output = "a.out.o";
        else if (do_run) output = "/tmp/rmox_run.bin";
        else output = "a.out";
    }
    if (do_run)
        obj_only = 0;
    if (ends_with(output, ".o"))
        obj_only = 1;
    if (ends_with(output, ".asm") || ends_with(output, ".s")) {
        fprintf(stderr, "rmoxc: assembly listing is not supported\n");
        return 1;
    }

    if (verbose)
        fprintf(stderr, "rmoxc: compiling %s -> %s%s\n", input, output,
                obj_only ? " (obj)" : " (binary)");

    //refuse to overwrite the source with the output binary
    if (input && output && strcmp(input, output) == 0) {
        fprintf(stderr, "rmoxc: refusing to overwrite source '%s' with -o\n", input);
        return 1;
    }
    if (input && output) {
        //also catch path/file.rmx vs ./path/file.rmx roughly via realpath if available
        char ri[4096], ro[PATH_MAX];
        if (realpath(input, ri) && realpath(output, ro) && strcmp(ri, ro) == 0) {
            fprintf(stderr, "rmoxc: refusing to overwrite source '%s' with -o\n", input);
            return 1;
        }
        //output is input with only extension changed? still ok. block .rmx/.rmh outputs
        size_t ol = strlen(output);
        if (ol >= 4 && (strcmp(output + ol - 4, ".rmx") == 0 || strcmp(output + ol - 4, ".rmh") == 0)) {
            fprintf(stderr, "rmoxc: refusing -o '%s' (looks like a source path)\n", output);
            return 1;
        }
    }

    char *source = read_file(input);
    if (!source) return 1;

    Compiler c;
    memset(&c, 0, sizeof c);
    lexer_init(&c, input, source);

    AstNode *program = parse_program(&c);
    if (!program || c.had_error) {
        fprintf(stderr, "rmoxc: parse failed (%d error(s))\n", c.error_count);
        free(source);
        return 1;
    }

    if (!resolve_imports_in(&c, program, input) || c.had_error) {
        fprintf(stderr, "rmoxc: import resolution failed (%d error(s))\n", c.error_count);
        free(source);
        return 1;
    }

    if (!check_names(&c, program) || c.had_error) {
        fprintf(stderr, "rmoxc: name check failed (%d error(s))\n", c.error_count);
        free(source);
        return 1;
    }

    if (!semantic_analyze(&c, program) || c.had_error) {
        fprintf(stderr, "rmoxc: semantic analysis failed (%d error(s))\n", c.error_count);
        free(source);
        return 1;
    }

    //native codegen
    if (strcmp(target_name, "aarch64") == 0)
        ncg_target_set(ncg_target_aarch64());
    else
        ncg_target_set(ncg_target_x86_64());

    char obj_path[1024];
    if (obj_only || ends_with(output, ".o"))
        snprintf(obj_path, sizeof obj_path, "%s", output);
    else
        snprintf(obj_path, sizeof obj_path, "%s.o", output);

    extern bool ncg_compile_to_obj(Compiler *c, AstNode *program, const char *obj_path);
    if (!ncg_compile_to_obj(&c, program, obj_path)) {
        fprintf(stderr, "rmoxc: native codegen failed for '%s'\n", input);
        free(source);
        return 1;
    }
    //link stdio if object references print*
    if (!need_stdio) {
        char nmcmd[1200];
        snprintf(nmcmd, sizeof nmcmd,
                 "nm -u '%s' 2>/dev/null | grep -E ' print($|_int$|_char$|_str$|_float$)' >/dev/null",
                 obj_path);
        if (system(nmcmd) == 0)
            need_stdio = 1;
    }

    if (obj_only || ends_with(output, ".o")) {
        if (verbose) printf("rmoxc: wrote %s\n", obj_path);
        compiler_free_ast(&c);
        free(source);
        return c.had_error ? 1 : 0;
    }

    {
        char cmd[2048];
        const char *rt = find_native_rt(argv[0]);
        char gcpath[1100];
        snprintf(gcpath, sizeof gcpath, "%s", rt);
        {
            char *slash = strrchr(gcpath, '/');
            if (slash) {
                snprintf(slash + 1, sizeof(gcpath) - (size_t)(slash + 1 - gcpath),
                         "gc_bundle.c");
            } else {
                snprintf(gcpath, sizeof gcpath,
                         "src/backend/cute/runtime/gc_bundle.c");
            }
        }
        if (access(rt, R_OK) != 0) {
            fprintf(stderr, "rmoxc: runtime not found: %s\n"
                            "  set RMOX_RT to an absolute path, e.g.\n"
                            "  export RMOX_RT=/path/to/rmox/src/backend/cute/runtime/rmox_rt.c\n",
                    rt);
            free(source);
            return 1;
        }
        if (access(gcpath, R_OK) != 0) {
            fprintf(stderr, "rmoxc: gc runtime not found: %s\n", gcpath);
            free(source);
            return 1;
        }
        if (access(obj_path, R_OK) != 0) {
            fprintf(stderr, "rmoxc: object missing after codegen: %s\n", obj_path);
            free(source);
            return 1;
        }
        //optional stdlibc/stdio.c only when include <stdio> was used
        char stdio_c[1100];
        stdio_c[0] = 0;
        if (need_stdio) {
            const char *root = find_repo_root(g_argv0);
            if (root && root[0]) {
                snprintf(stdio_c, sizeof stdio_c, "%s/src/stdlibc/stdio.c", root);
                if (access(stdio_c, R_OK) != 0)
                    snprintf(stdio_c, sizeof stdio_c, "%s/stdlibc/stdio.c", root);
            }
            if (!stdio_c[0] || access(stdio_c, R_OK) != 0) {
                if (access("src/stdlibc/stdio.c", R_OK) == 0)
                    snprintf(stdio_c, sizeof stdio_c, "src/stdlibc/stdio.c");
                else if (access("stdlibc/stdio.c", R_OK) == 0)
                    snprintf(stdio_c, sizeof stdio_c, "stdlibc/stdio.c");
                else {
                    char tmp[1100];
                    snprintf(tmp, sizeof tmp, "%s", rt);
                    char *s = strstr(tmp, "/backend/");
                    if (s) {
                        *s = 0;
                        snprintf(stdio_c, sizeof stdio_c, "%s/stdlibc/stdio.c", tmp);
                    }
                }
            }
            if (!stdio_c[0] || access(stdio_c, R_OK) != 0) {
                fprintf(stderr, "rmoxc: stdio requested but not found (set RMOX_INCLUDE)\n");
                free(source);
                return 1;
            }
        }
        const char *link_cc = pick_link_cc(target_name);
        if (!link_cc) {
            fprintf(stderr,
                    "rmoxc: no aarch64 linker found\n"
                    "  install: sudo apt install gcc-aarch64-linux-gnu qemu-user\n"
                    "  object was written (use -c): %s\n",
                    obj_path);
            free(source);
            return 1;
        }
        int is_a64 = (target_name && strcmp(target_name, "aarch64") == 0);
        int clang_cross = is_a64 && strcmp(link_cc, "clang") == 0;
        //aarch64 binaries are linked -static so qemu-user can run without a sysroot
        const char *pie = is_a64 ? "-static" : "-no-pie";
        if (need_stdio && stdio_c[0]) {
            if (clang_cross)
                snprintf(cmd, sizeof cmd,
                         "%s --target=aarch64-linux-gnu %s -O0 -o '%s' '%s' '%s' '%s' '%s'",
                         link_cc, pie, output, obj_path, rt, gcpath, stdio_c);
            else
                snprintf(cmd, sizeof cmd,
                         "%s %s -O0 -o '%s' '%s' '%s' '%s' '%s'",
                         link_cc, pie, output, obj_path, rt, gcpath, stdio_c);
        } else {
            if (clang_cross)
                snprintf(cmd, sizeof cmd,
                         "%s --target=aarch64-linux-gnu %s -O0 -o '%s' '%s' '%s' '%s'",
                         link_cc, pie, output, obj_path, rt, gcpath);
            else
                snprintf(cmd, sizeof cmd,
                         "%s %s -O0 -o '%s' '%s' '%s' '%s'",
                         link_cc, pie, output, obj_path, rt, gcpath);
        }
        int st = system(cmd);
        if (st != 0) {
            fprintf(stderr, "rmoxc: link failed (exit %d)\n  cmd: %s\n", st, cmd);
            free(source);
            return 1;
        }
        if (verbose) printf("rmoxc: %s -> %s (via %s)\n", obj_path, output, link_cc);
    }

    if (do_run) {
        char runc[1200];
        int is_a64 = (target_name && strcmp(target_name, "aarch64") == 0);
        if (is_a64) {
            //on x86 host run through qemu-user if present
            if (command_exists("qemu-aarch64"))
                snprintf(runc, sizeof runc, "qemu-aarch64 '%s%s'",
                         strchr(output, '/') ? "" : "./", output);
            else if (command_exists("qemu-aarch64-static"))
                snprintf(runc, sizeof runc, "qemu-aarch64-static '%s%s'",
                         strchr(output, '/') ? "" : "./", output);
            else {
                fprintf(stderr,
                        "rmoxc: aarch64 binary built, but cannot run on this host\n"
                        "  install qemu-user: sudo apt install qemu-user\n"
                        "  binary: %s\n", output);
                compiler_free_ast(&c);
                free(source);
                return 1;
            }
        } else {
            snprintf(runc, sizeof runc, "'%s%s'", strchr(output, '/') ? "" : "./", output);
        }
        int rc = system(runc);
        compiler_free_ast(&c);
        free(source);
        return WIFEXITED(rc) ? WEXITSTATUS(rc) : 1;
    }

    compiler_free_ast(&c);
    free(source);
    return 0;
}
