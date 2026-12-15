//rmox_rt.c

//
// Role: C runtime linked into -native binaries.
// print, traps, str_concat, async stubs, generator-adjacent helpers.
//
//
// Runtime for the experimental -native backend.
//
// The NASM path embeds these helpers in the generated assembly.
// Native objects are pure code+rodata, so we link this C file
// instead and keep the same symbol names the IR expects.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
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

int64_t rand_int(int64_t limit) {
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

int64_t __rmox_sret[16];

int64_t *__rmox_sret_ptr(void) {
    return __rmox_sret;
}

//--- async / task stubs (cooperative placeholders) ---

enum { RMOX_TASK_MAX = 32 };

static int64_t __rmox_tasks[RMOX_TASK_MAX];
static int64_t __rmox_task_pids[RMOX_TASK_MAX];
static int __rmox_task_n;

int64_t __rmox_fork(void) {
    //no real fork in -native stub; return 0 as parent path
    return 0;
}

int64_t __rmox_task_reserve(void) {
    if (__rmox_task_n >= RMOX_TASK_MAX) return -1;
    int id = __rmox_task_n++;
    __rmox_tasks[id] = 0;
    __rmox_task_pids[id] = 0;
    return id;
}

void __rmox_task_set_pid(int64_t id, int64_t pid) {
    if (id >= 0 && id < RMOX_TASK_MAX) __rmox_task_pids[id] = pid;
}

void __rmox_task_set_val(int64_t id, int64_t val) {
    if (id >= 0 && id < RMOX_TASK_MAX) __rmox_tasks[id] = val;
}

void __rmox_task_done(void) {
    if (__rmox_task_n > 0) __rmox_task_n--;
}

int64_t __rmox_await(int64_t id) {
    if (id >= 0 && id < RMOX_TASK_MAX) return __rmox_tasks[id];
    return 0;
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


char *str_concat(const char *a, const char *b) {
    if (!a) a = "";
    if (!b) b = "";
    size_t na = 0, nb = 0;
    while (a[na]) na++;
    while (b[nb]) nb++;
    char *dst = __rmox_strbuf_ptr();
    size_t n = 0;
    for (size_t i = 0; i < na && n + 1 < 256; i++) dst[n++] = a[i];
    for (size_t i = 0; i < nb && n + 1 < 256; i++) dst[n++] = b[i];
    dst[n] = 0;
    return dst;
}


long min(long a, long b) { return a < b ? a : b; }
long max(long a, long b) { return a > b ? a : b; }
void assert(long cond) {
    if (!cond) {
        const char *m = "assert failed\n";
        write(2, m, 14);
        _exit(1);
    }
}


//
// 2.3 native parity helpers (names match IR / NASM runtime)
//

//
// Float args from IR arrive in the integer register (bits of f32),
// not necessarily in xmm0, so accept uint32 payload.
//
void print_float(uint32_t bits) {
    float f;
    memcpy(&f, &bits, sizeof(f));
    printf("%g", (double)f);
    fflush(stdout);
}

char *input(void) {
    char *dst = __rmox_strbuf_ptr();
    if (!fgets(dst, RMOX_STRBUF_LEN, stdin)) {
        dst[0] = 0;
        return dst;
    }
    size_t n = strlen(dst);
    if (n > 0 && dst[n - 1] == '\n')
        dst[n - 1] = 0;
    return dst;
}

// IR often lowers abs inline; keep a 64-bit helper for direct calls
int64_t rmox_abs(int64_t x) {
    return x < 0 ? -x : x;
}

int64_t clamp(int64_t x, int64_t lo, int64_t hi) {
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

int64_t sign(int64_t x) {
    if (x > 0) return 1;
    if (x < 0) return -1;
    return 0;
}
