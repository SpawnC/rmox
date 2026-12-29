//import_resolve.c
//expands import/include: parse each target once and splice its decls
//into the program in place of the AST_IMPORT node.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "compiler.h"
#include <limits.h>
#include <unistd.h>
#include <sys/stat.h>

#define MAX_IMPORTED 512

extern int need_stdio;
extern const char *g_argv0;
const char *find_repo_root(const char *argv0);
int resolve_imports_in(Compiler *host, AstNode *program, const char *from_file);

typedef struct {
    AstNode **items;
    int count;
} DeclList;

static char *seen[MAX_IMPORTED];
static int seen_count;

static void push(DeclList *l, AstNode *n) {
    l->items = xrealloc(l->items, sizeof *l->items * (size_t)(l->count + 1));
    l->items[l->count++] = n;
}

//1 = new file, 0 = already loaded, -1 = table full
static int mark_seen(const char *path) {
    char full[PATH_MAX];
    if (!realpath(path, full)) snprintf(full, sizeof full, "%s", path);
    for (int i = 0; i < seen_count; i++)
        if (strcmp(seen[i], full) == 0) return 0;
    if (seen_count >= MAX_IMPORTED) return -1;
    seen[seen_count++] = strndup_own(full, strlen(full));
    return 1;
}

static int is_file(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode) && access(path, R_OK) == 0;
}

//<dir>/name, name.rmx, name.rmh, name/src/main.rmx, name/main.rmx
static int try_dir(const char *dir, const char *name, char *out, size_t cap) {
    static const char *suf[] = { "", ".rmx", ".rmh", "/src/main.rmx", "/main.rmx" };
    for (size_t i = 0; i < sizeof suf / sizeof *suf; i++) {
        int n = dir && dir[0]
            ? snprintf(out, cap, "%s/%s%s", dir, name, suf[i])
            : snprintf(out, cap, "%s%s", name, suf[i]);
        if (n > 0 && (size_t)n < cap && is_file(out)) return 1;
    }
    return 0;
}

//colon-separated list from an environment variable
static int try_env(const char *var, const char *name, char *out, size_t cap) {
    const char *p = getenv(var);
    while (p && *p) {
        size_t n = strcspn(p, ":");
        char dir[PATH_MAX];
        if (n > 0 && n < sizeof dir) {
            memcpy(dir, p, n);
            dir[n] = 0;
            if (try_dir(dir, name, out, cap)) return 1;
        }
        p += n;
        if (*p == ':') p++;
    }
    return 0;
}

//every path = "..." in ./rmox.toml
static int try_toml(const char *name, char *out, size_t cap) {
    FILE *f = fopen("rmox.toml", "r");
    if (!f) return 0;
    char line[1024];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        char *s = line + strspn(line, " \t");
        if (*s == '#') continue;
        char *p = strstr(s, "path");
        if (!p) continue;
        p += 4;
        p += strspn(p, " \t");
        if (*p++ != '=') continue;
        p += strspn(p, " \t");
        if (*p++ != '"') continue;
        char *end = strchr(p, '"');
        if (!end) continue;
        *end = 0;
        //path may point at the package itself or at a folder of packages
        found = try_dir(p, name, out, cap) ||
                try_dir(p, "src/main.rmx", out, cap);
    }
    fclose(f);
    return found;
}

static int find_module(const char *name, int angled, const char *from,
                       char *out, size_t cap) {
    if (name[0] == '/') return try_dir("", name, out, cap);

    if (angled) {
        if (try_env("RMOX_INCLUDE", name, out, cap)) return 1;
        const char *root = find_repo_root(g_argv0);
        if (root) {
            char dir[PATH_MAX];
            snprintf(dir, sizeof dir, "%s/src/stdlibc", root);
            if (try_dir(dir, name, out, cap)) return 1;
        }
        return try_dir("/usr/local/include/rmox", name, out, cap) ||
               try_dir("/usr/include/rmox", name, out, cap);
    }

    char base[PATH_MAX], sub[PATH_MAX];
    snprintf(base, sizeof base, "%s", from);
    char *slash = strrchr(base, '/');
    if (slash) *slash = 0;
    else snprintf(base, sizeof base, ".");

    if (try_dir(base, name, out, cap)) return 1;
    if (try_env("RMOX_PATH", name, out, cap)) return 1;
    static const char *local[] = { "lib", "deps" };
    for (int i = 0; i < 2; i++) {
        snprintf(sub, sizeof sub, "%s/%s", base, local[i]);
        if (try_dir(sub, name, out, cap)) return 1;
        if (try_dir(local[i], name, out, cap)) return 1;
    }
    return try_env("RMOX_DEPS", name, out, cap) || try_toml(name, out, cap);
}

static int expand(Compiler *host, AstNode *program, const char *from, DeclList *out);

static int load(Compiler *host, AstNode *imp, const char *from, DeclList *out) {
    const char *raw = imp->as.import.path;
    if (!raw || !raw[0]) {
        error_at_node(host, imp, "import needs a module name");
        return 0;
    }
    char name[PATH_MAX];
    size_t n = strlen(raw);
    if (n >= 2 && raw[0] == '"' && raw[n - 1] == '"') { raw++; n -= 2; }
    snprintf(name, sizeof name, "%.*s", (int)n, raw);

    char path[PATH_MAX];
    if (!find_module(name, imp->as.import.angled, from, path, sizeof path)) {
        error_at_node(host, imp, "cannot find module '%s'", name);
        return 0;
    }

    const char *leaf = strrchr(path, '/');
    leaf = leaf ? leaf + 1 : path;
    if (imp->as.import.angled && strcmp(leaf, "stdio.rmh") == 0)
        need_stdio = 1;

    int fresh = mark_seen(path);
    if (fresh == 0) return 1;
    if (fresh < 0) {
        error_at_node(host, imp, "too many imports");
        return 0;
    }

    //the AST keeps pointers into these, so they live until exit
    char *file = strndup_own(path, strlen(path));
    char *source = read_file(file);
    if (!source) return 0;
    Compiler *sub = xmalloc(sizeof *sub);
    memset(sub, 0, sizeof *sub);
    lexer_init(sub, file, source);

    AstNode *prog = parse_program(sub);
    if (!prog || sub->had_error) {
        error_at_node(host, imp, "failed to parse module '%s'", file);
        return 0;
    }
    return expand(host, prog, file, out);
}

static int expand(Compiler *host, AstNode *program, const char *from, DeclList *out) {
    int ok = 1;
    for (int i = 0; i < program->as.block.stmt_count; i++) {
        AstNode *d = program->as.block.stmts[i];
        if (d && d->kind == AST_IMPORT) {
            if (!load(host, d, from, out)) ok = 0;
        } else {
            push(out, d);
        }
    }
    return ok;
}

int resolve_imports_in(Compiler *host, AstNode *program, const char *from_file) {
    if (!host || !program || program->kind != AST_BLOCK) return 0;
    mark_seen(from_file);
    DeclList out = { NULL, 0 };
    int ok = expand(host, program, from_file, &out);
    free(program->as.block.stmts);
    program->as.block.stmts = out.items;
    program->as.block.stmt_count = out.count;
    return ok;
}
