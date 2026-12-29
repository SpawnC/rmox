//paths.c
//repo root, runtime path, linker cc selection, shared driver flags.
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include "compiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int need_stdio = 0;
const char *g_argv0 = NULL;

static char g_native_rt_path[1024];
static char g_repo_root[1024];

//directory that contains src/stdlibc (repo root or install prefix)
const char *find_repo_root(const char *argv0) {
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

const char *find_native_rt(const char *argv0) {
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


int command_exists(const char *name) {
    char cmd[512];
    snprintf(cmd, sizeof cmd, "command -v %s >/dev/null 2>&1", name);
    return system(cmd) == 0;
}

//pick host or cross C compiler for the final link step
const char *pick_link_cc(const char *target_name) {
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
