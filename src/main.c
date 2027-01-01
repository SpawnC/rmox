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

extern int need_stdio;
extern const char *g_argv0;
const char *find_repo_root(const char *argv0);
const char *find_native_rt(const char *argv0);
int command_exists(const char *name);
const char *pick_link_cc(const char *target_name);
int resolve_imports_in(Compiler *host, AstNode *program, const char *from_file);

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
        //optional stdlibc/stdio.c when include <stdio> or nm finds unresolved print*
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
                fprintf(stderr, "rmoxc: stdio requested but src/stdlibc/stdio.c not found (rebuild in repo tree or set RMOX_SRC_ROOT)\n");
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
