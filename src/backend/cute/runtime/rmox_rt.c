//rmox_rt.c
//
// Runtime for the experimental -native backend.
//
// The NASM path embeds these helpers in the generated assembly.
// Native objects are pure code+rodata, so we link this C file
// instead and keep the same symbol names the IR expects.
//

#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <errno.h>

//--- basic I/O ---

void print(const char *s) {
    if (!s) return;
    fputs(s, stdout);
    fflush(stdout);
}

void print_int(int64_t v) {
    printf("%lld", (long long)v);
    fflush(stdout);
}

void print_char(int64_t c) {
    unsigned char ch = (unsigned char)c;
    fwrite(&ch, 1, 1, stdout);
    fflush(stdout);
}

void print_str(const char *s) {
    print(s);
}

//same output as the NASM path: 6 truncated fractional digits
void print_float(int64_t bits) {
    uint32_t u = (uint32_t)bits;
    float x;
    memcpy(&x, &u, sizeof x);
    if (x != x) { print("nan"); return; }
    if ((u & 0x7fffffffu) == 0x7f800000u) { print((u >> 31) ? "-inf" : "inf"); return; }
    if (u >> 31) x = -x;
    long long ip = (long long)x;
    float scaled = (x - (float)ip) * 1000000.0f;
    long long frac = (long long)scaled;
    if (frac < 0) frac = 0;
    if (frac >= 1000000) { frac = 0; ip++; }
    printf("%s%lld.%06lld", (u >> 31) ? "-" : "", ip, frac);
    fflush(stdout);
}

//--- exit / panic ---

void __rmox_exit(int64_t code) {
    exit((int)code);
}

void panic(const char *msg) {
    if (msg) fprintf(stderr, "panic: %s\n", msg);
    else fprintf(stderr, "panic\n");
    fflush(stderr);
    exit(1);
}

void __rmox_bounds(void) {
    fprintf(stderr, "rmox: bounds check failed\n");
    fflush(stderr);
    exit(1);
}

void __rmox_div0(void) {
    fprintf(stderr, "rmox: division by zero\n");
    fflush(stderr);
    exit(1);
}

//--- input ---

int64_t input_int(void) {
    long long v = 0;
    if (scanf("%lld", &v) != 1) return 0;
    return (int64_t)v;
}

//--- rng (matches emit LCG shape) ---

static uint64_t __rmox_seed;

//IR calls "rand"; the asm label avoids clashing with libc's int rand(void)
int64_t rmox_rand(int64_t limit) __asm__("rand");

int64_t rmox_rand(int64_t limit) {
    if (__rmox_seed == 0) __rmox_seed = 1234567ull;
    __rmox_seed = __rmox_seed * 1103515245ull + 12345ull;
    if (limit <= 0) return 0;
    return (int64_t)(__rmox_seed % (uint64_t)limit);
}


//--- string buffers for concat / scratch ---

enum { RMOX_STRBUFS = 64, RMOX_STRBUF_LEN = 256 };

static char __rmox_strbufs[RMOX_STRBUFS][RMOX_STRBUF_LEN];
static int __rmox_strbuf_i;
static char __rmox_strbuf[RMOX_STRBUF_LEN];

char *__rmox_strbuf_ptr(void) {
    int i = __rmox_strbuf_i++;
    if (i >= RMOX_STRBUFS) {
        __rmox_strbuf_i = 1;
        i = 0;
    }
    __rmox_strbufs[i][0] = 0;
    return __rmox_strbufs[i];
}

//simple concat into rotating buffers (len-limited)
char *__rmox_strcat(const char *a, const char *b) {
    char *dst = __rmox_strbuf_ptr();
    size_t n = 0;
    if (a) {
        while (*a && n + 1 < RMOX_STRBUF_LEN) dst[n++] = *a++;
    }
    if (b) {
        while (*b && n + 1 < RMOX_STRBUF_LEN) dst[n++] = *b++;
    }
    dst[n] = 0;
    return dst;
}

int64_t __rmox_strlen(const char *s) {
    if (!s) return 0;
    return (int64_t)strlen(s);
}

//--- struct return scratch (8 slots x 8 bytes) ---

static int64_t __rmox_sret[8];

int64_t *__rmox_sret_ptr(void) {
    return __rmox_sret;
}

//--- async: fork + pipe + waitpid, same model as the NASM path ---

enum { RMOX_TASK_MAX = 16 };

static struct {
    int rfd, wfd;
    pid_t pid;
    int64_t val;
} __rmox_tasks[RMOX_TASK_MAX];
static int __rmox_task_n;

static void __rmox_task_die(const char *what) {
    perror(what);
    exit(1);
}

int64_t __rmox_task_reserve(void) {
    if (__rmox_task_n >= RMOX_TASK_MAX) {
        fprintf(stderr, "rmox: too many tasks\n");
        exit(1);
    }
    int fd[2];
    if (pipe(fd) != 0) __rmox_task_die("rmox: pipe");
    int id = __rmox_task_n++;
    __rmox_tasks[id].rfd = fd[0];
    __rmox_tasks[id].wfd = fd[1];
    __rmox_tasks[id].pid = 0;
    __rmox_tasks[id].val = 0;
    return id;
}

int64_t __rmox_fork(void) {
    fflush(NULL);
    pid_t pid = fork();
    if (pid < 0) __rmox_task_die("rmox: fork");
    return pid;
}

void __rmox_task_set_pid(int64_t id, int64_t pid) {
    if (id < 0 || id >= __rmox_task_n) return;
    __rmox_tasks[id].pid = (pid_t)pid;
    close(__rmox_tasks[id].wfd);
}

void __rmox_task_set_val(int64_t id, int64_t val) {
    if (id < 0 || id >= __rmox_task_n) return;
    if (write(__rmox_tasks[id].wfd, &val, sizeof val) != (ssize_t)sizeof val)
        __rmox_task_die("rmox: task write");
}

int64_t __rmox_await(int64_t id) {
    if (id < 0 || id >= __rmox_task_n) return 0;
    if (__rmox_tasks[id].pid > 0) {
        int64_t v = 0;
        //read before waitpid so the child can never block on the pipe
        if (read(__rmox_tasks[id].rfd, &v, sizeof v) != (ssize_t)sizeof v) v = 0;
        waitpid(__rmox_tasks[id].pid, NULL, 0);
        close(__rmox_tasks[id].rfd);
        __rmox_tasks[id].pid = 0;
        __rmox_tasks[id].val = v;
    }
    return __rmox_tasks[id].val;
}

//--- memory helpers used by some generated patterns ---

void *rmx_raw_alloc(size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) {
        fprintf(stderr, "rmox: out of memory\n");
        exit(1);
    }
    return p;
}

void rmx_raw_free(void *p) {
    free(p);
}

void *rmx_raw_realloc(void *ptr, size_t new_size) {
    void *p = realloc(ptr, new_size ? new_size : 1);
    if (!p) {
        fprintf(stderr, "rmox: out of memory\n");
        exit(1);
    }
    return p;
}
