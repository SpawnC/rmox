//main.c

//
// Role: compiler driver.
// Parses flags, runs lexer/parser/checker/semantic/IR, then NASM or -native.
//
#define _POSIX_C_SOURCE 200809L
#include "compiler.h"
#include "backend/cute/include/cute/target.h"
#include <stdio.h>
#include <stdlib.h>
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
    (void)c;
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
        "rMox compiler (rmoxc) %s - IR -> x86-64\n"
        "Usage: %s [options] <file.rmx>\n"
        "\n"
        "Options:\n"
        "  -o <file>     output file (default: a.out binary, or *.asm with -S)\n"
        "  -S            emit NASM assembly only (do not assemble/link)\n"
        "  -c            assemble to object file only (no link)\n"
        "  -run          compile, link, and execute immediately\n"
        "  -v, --version print version and exit\n"
        "  --verbose     extra progress messages\n"
        "  --help        show this help\n"
        "\n"
        "Pipeline: parse -> import -> check -> semantic -> IR -> NASM\n"
        "          -> nasm -f elf64 -> ld  (when not -S)\n"
        "Set NASM=/path/to/nasm if it is not on PATH.\n",
        RMOX_VERSION_STRING, prog);
}


static int find_nasm(char *path, size_t path_sz) {
    const char *env = getenv("NASM");
    if (env && env[0] && access(env, X_OK) == 0) {
        snprintf(path, path_sz, "%s", env);
        return 1;
    }
    static const char *candidates[] = {
        "nasm",
        "/tmp/nasm-install/bin/nasm",
        "/usr/bin/nasm",
        "/usr/local/bin/nasm",
        NULL
    };
    for (int i = 0; candidates[i]; i++) {
        if (strchr(candidates[i], '/')) {
            if (access(candidates[i], X_OK) == 0) {
                snprintf(path, path_sz, "%s", candidates[i]);
                return 1;
            }
        } else {

            const char *pathenv = getenv("PATH");
            if (!pathenv) continue;
            char buf[4096];
            snprintf(buf, sizeof buf, "%s", pathenv);
            char *dir = buf;
            while (dir && *dir) {
                char *colon = strchr(dir, ':');
                if (colon) *colon = '\0';
                char full[4600];
                snprintf(full, sizeof full, "%s/%s", dir, candidates[i]);
                if (access(full, X_OK) == 0) {
                    snprintf(path, path_sz, "%s", full);
                    return 1;
                }
                dir = colon ? colon + 1 : NULL;
            }
        }
    }
    return 0;
}

static int ends_with(const char *s, const char *suf) {
    size_t ls = strlen(s), lf = strlen(suf);
    return ls >= lf && strcmp(s + ls - lf, suf) == 0;
}



static int path_is_safe(const char *p) {
    if (!p || !*p) return 0;
    for (const unsigned char *s = (const unsigned char *)p; *s; s++) {
        unsigned char c = *s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '/' || c == '.' ||
            c == '_' || c == '-' || c == '+')
            continue;
        return 0;
    }
    return 1;
}

static int run_cmd(const char *cmd, int verbose) {
    if (verbose)
        fprintf(stderr, "rmoxc: %s\n", cmd);
    int st = system(cmd);
    if (st == -1) return 127;
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    return 1;
}


#define MAX_IMPORTED 512
static char *imported_files[MAX_IMPORTED];
static int imported_count = 0;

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


    //Snapshot import nodes first - prepend_decl shifts indices.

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
        if (!d->as.import_path) {
            diag_error(host, d, "r1", "import without path");
            continue;
        }

        char rel[512];
        snprintf(rel, sizeof rel, "%s", d->as.import_path);
        strip_quotes(rel);


        if (!strchr(rel, '.') && !strchr(rel, '/')) {
            size_t L = strlen(rel);
            if (L + 5 < sizeof rel) {
                strcat(rel, ".rmx");
            }
        }


        
        char candidates[64][1024];
        int nc = 0;
        path_join(candidates[nc++], sizeof candidates[0], dir, rel);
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
        //
        // package paths: deps/ next to the importer and cwd.
        // import "util" tries deps/util.rmx, deps/util/src/main.rmx, etc.
        //
        path_join(candidates[nc++], sizeof candidates[0], "deps", rel);
        {
            char depdir[600];
            snprintf(depdir, sizeof depdir, "%s/deps", dir);
            path_join(candidates[nc++], sizeof candidates[0], depdir, rel);
        }
        {
            // strip .rmx for package-dir layout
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
        }
        {
            // RMOX_DEPS=path:path like RMOX_PATH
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
        //
        // Paths listed in local rmox.toml [deps] path = "..."
        //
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

static const char *find_native_rt(const char *argv0) {
    const char *env = getenv("RMOX_RT");
    if (env && access(env, R_OK) == 0) return env;
    static const char *rel[] = {
        "src/backend/cute/runtime/rmox_rt.c",
        "backend/cute/runtime/rmox_rt.c",
        "runtime/rmox_rt.c",
        NULL
    };
    for (int i = 0; rel[i]; i++) {
        if (access(rel[i], R_OK) == 0) return rel[i];
    }
    //
    // Search next to the rmoxc binary: <bindir>/../src/backend/cute/runtime/rmox_rt.c
    //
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

int main(int argc, char **argv) {
    const char *input  = NULL;
    const char *output = NULL;
    int verbose = 0;
    int asm_only = 0;
    int obj_only = 0;
    int do_run = 0;
    int native_backend = 0;
    const char *target_name = "x86_64";


    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
            output = argv[++i];
        } else if (strcmp(argv[i], "-S") == 0) {
            asm_only = 1;
        } else if (strcmp(argv[i], "-c") == 0) {
            obj_only = 1;
        } else if (strcmp(argv[i], "-run") == 0) {
            do_run = 1;
        } else if (strcmp(argv[i], "-native") == 0) {
            native_backend = 1;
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
            native_backend = 1;

        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("rmoxc %s (IR+NASM default, -native, deps, rmh)\n", RMOX_VERSION_STRING);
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
        if (asm_only) output = "a.out.asm";
        else if (obj_only) output = "a.out.o";
        else if (do_run) output = "/tmp/rmox_run.bin";
        else output = "a.out";
    }
    if (do_run) {
        asm_only = 0;
        obj_only = 0;
    }

    if (ends_with(output, ".asm") || ends_with(output, ".s"))
        asm_only = 1;
    if (ends_with(output, ".o") && !asm_only)
        obj_only = 1;

    if (verbose)
        fprintf(stderr, "rmoxc: compiling %s -> %s%s\n", input, output,
                asm_only ? " (asm)" : obj_only ? " (obj)" : " (binary)");

    char *source = read_file(input);
    if (!source) return 1;

    Compiler c;
    memset(&c, 0, sizeof c);


    lexer_init(&c, input, source);
    AstNode *program = parse_program(&c);
    if (c.error_count > 0) {
        fprintf(stderr, "rmoxc: %d error(s) in parse phase\n", c.error_count);
        free(source);
        return 1;
    }


    mark_imported(input);
    if (!resolve_imports_in(&c, program, input)) {
        fprintf(stderr, "rmoxc: import resolution failed\n");
        free(source);
        return 1;
    }
    if (c.error_count > 0) {
        fprintf(stderr, "rmoxc: %d error(s) in import phase\n", c.error_count);
        free(source);
        return 1;
    }


    if (!check_names(&c, program)) {
        fprintf(stderr, "rmoxc: name check failed\n");
        free(source);
        return 1;
    }


    if (!semantic_analyze(&c, program)) {
        fprintf(stderr, "rmoxc: semantic analysis failed\n");
        free(source);
        return 1;
    }


    char asm_path[512];
    char obj_path[512];
    int temp_asm = 0;
    int temp_obj = 0;

    if (asm_only) {
        snprintf(asm_path, sizeof asm_path, "%s", output);
    } else {
        snprintf(asm_path, sizeof asm_path, "%s.rmox.asm", output);
        temp_asm = 1;
    }

    if (native_backend) {
        // select ISA for -native object emission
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
            return 1;
        }
        if (obj_only || ends_with(output, ".o")) {
            if (verbose) printf("rmoxc: -native wrote %s\n", obj_path);
            return c.had_error ? 1 : 0;
        }
        //link with ld
        {
            char cmd[2048];
            {
                const char *rt = find_native_rt(argv[0]);
                snprintf(cmd, sizeof cmd, "gcc -no-pie -o %s %s %s", output, obj_path, rt);
            }

            int st = system(cmd);
            if (st != 0) {
                fprintf(stderr, "rmoxc: -native: ld failed for %s\n", obj_path);
                return 1;
            }
            if (verbose) printf("rmoxc: -native %s -> %s\n", obj_path, output);
            if (do_run) {
                char runc[1100];
                snprintf(runc, sizeof runc, "%s", output);
                int rc = system(runc);
                return WIFEXITED(rc) ? WEXITSTATUS(rc) : 1;
            }
            return 0;
        }
    }
    if (!ir_compile(&c, program, asm_path)) {
        fprintf(stderr, "rmoxc: code generation failed\n");
        free(source);
        return 1;
    }

    if (asm_only) {
        printf("rmoxc: %s -> %s\n", input, asm_path);
        compiler_free_ast(&c);
        free(source);
        return 0;
    }


    char nasm[512];
    if (!path_is_safe(output) || !path_is_safe(asm_path)) {
        fprintf(stderr, "rmoxc: unsafe output path (refusing shell metacharacters)\n");
        free(source);
        return 1;
    }

    if (!find_nasm(nasm, sizeof nasm)) {
        fprintf(stderr,
            "rmoxc: nasm not found - assembly left at %s\n"
            "        install nasm or set NASM=/path/to/nasm\n"
            "        (or use -S to emit assembly only)\n",
            asm_path);
        free(source);
        return 1;
    }

    if (obj_only) {
        snprintf(obj_path, sizeof obj_path, "%s", output);
    } else {
        snprintf(obj_path, sizeof obj_path, "%s.rmox.o", output);
        temp_obj = 1;
    }

    {
        char cmd[2048];
        snprintf(cmd, sizeof cmd, "\"%s\" -f elf64 -o \"%s\" \"%s\"",
                 nasm, obj_path, asm_path);
        int rc = run_cmd(cmd, verbose);
        if (rc != 0) {
            fprintf(stderr, "rmoxc: nasm failed (exit %d)\n", rc);
            free(source);
            return 1;
        }
    }

    if (obj_only) {
        if (temp_asm) unlink(asm_path);
        printf("rmoxc: %s -> %s\n", input, obj_path);
        free(source);
        return 0;
    }


    {
        char cmd[2048];
        snprintf(cmd, sizeof cmd, "ld -o \"%s\" \"%s\"", output, obj_path);
        int rc = run_cmd(cmd, verbose);
        if (rc != 0) {
            fprintf(stderr, "rmoxc: ld failed (exit %d)\n", rc);
            free(source);
            return 1;
        }
    }

    if (temp_asm) unlink(asm_path);
    if (temp_obj) unlink(obj_path);

    printf("rmoxc: %s -> %s\n", input, output);

    if (do_run) {
        char cmd[1024];
        snprintf(cmd, sizeof cmd, "\"%s\"", output);
        int rc = run_cmd(cmd, verbose);
        compiler_free_ast(&c);
        free(source);
        return rc;
    }

    compiler_free_ast(&c);
    free(source);
    return 0;
}
