//rmox_rt.c

//role: C runtime linked into compiled programs.
//print, traps, str_concat, async stubs, generator-adjacent helpers.
//native objects are pure code+rodata, so we link this C file
//instead and keep the same symbol names the IR expects.

//expose POSIX under -std=c11
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif

#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE 1
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <sys/mman.h>

void panic(const char *msg);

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

void __rmox_null(void) {
    fprintf(stderr, "rmox: null pointer dereference\n");
    fflush(stderr);
    exit(1);
}

void __rmox_div0(void) {
    fprintf(stderr, "rmox: division by zero\n");
    fflush(stderr);
    exit(1);
}

static void __rmox_on_sigsegv(int sig) {
    (void)sig;
    const char msg[] = "rmox: segmentation fault (stack overflow or bad pointer?)\n";
    //async-signal-safe write
    write(2, msg, sizeof msg - 1);
    _exit(139);
}

__attribute__((constructor))
static void __rmox_install_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = __rmox_on_sigsegv;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESETHAND;
    sigaction(SIGSEGV, &sa, NULL);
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

char *str_concat(const char *a, const char *b);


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
    return str_concat(a, b);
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

//--- async / task (fork + shared value slot) ---

enum { RMOX_TASK_MAX = 64 };

static int64_t __rmox_tasks[RMOX_TASK_MAX];
static int64_t __rmox_task_pids[RMOX_TASK_MAX];
static int __rmox_task_n;
static int64_t *__rmox_shared_vals; //mmap MAP_SHARED so child can publish full int64

static void __rmox_ensure_shared(void) {
    if (__rmox_shared_vals) return;
    void *p = mmap(NULL, sizeof(int64_t) * RMOX_TASK_MAX,
                   PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) {
        fprintf(stderr, "rmox: mmap for spawn/await failed\n");
        exit(1);
    }
    memset(p, 0, sizeof(int64_t) * RMOX_TASK_MAX);
    __rmox_shared_vals = (int64_t *)p;
}

int64_t __rmox_fork(void) {
    pid_t pid = fork();
    return (int64_t)pid;
}

int64_t __rmox_task_reserve(void) {
    __rmox_ensure_shared();
    if (__rmox_task_n >= RMOX_TASK_MAX) return -1;
    int id = __rmox_task_n++;
    __rmox_tasks[id] = 0;
    __rmox_task_pids[id] = 0;
    __rmox_shared_vals[id] = 0;
    return id;
}

void __rmox_task_set_pid(int64_t id, int64_t pid) {
    if (id >= 0 && id < RMOX_TASK_MAX) __rmox_task_pids[id] = pid;
}

void __rmox_task_set_val(int64_t id, int64_t val) {
    if (id >= 0 && id < RMOX_TASK_MAX) {
        __rmox_tasks[id] = val;
        if (__rmox_shared_vals) __rmox_shared_vals[id] = val;
    }
}

void __rmox_task_done(void) {
    if (__rmox_task_n > 0) __rmox_task_n--;
}

int64_t __rmox_await(int64_t id) {
    if (id < 0 || id >= RMOX_TASK_MAX) return 0;
    int64_t pid = __rmox_task_pids[id];
    if (pid > 0) {
        int st = 0;
        waitpid((pid_t)pid, &st, 0);
        //prefer full int64 from shared slot (child wrote before exit)
        if (__rmox_shared_vals)
            __rmox_tasks[id] = __rmox_shared_vals[id];
        else if (WIFEXITED(st))
            __rmox_tasks[id] = WEXITSTATUS(st);
        else
            __rmox_tasks[id] = st;
        __rmox_task_pids[id] = 0;
    }
    return __rmox_tasks[id];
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


//names used by ir (language-level raw_alloc)
void *raw_alloc(size_t size) { return rmx_raw_alloc(size); }
void raw_free(void *p) { rmx_raw_free(p); }
void *raw_realloc(void *ptr, size_t new_size) { return rmx_raw_realloc(ptr, new_size); }

//child: args are (task_id, value). write full int64 into shared slot, then exit 0.
void __rmox_task_exit(int64_t id, int64_t val) {
    if (__rmox_shared_vals && id >= 0 && id < RMOX_TASK_MAX)
        __rmox_shared_vals[id] = val;
    _exit(0);
}

char *str_concat(const char *a, const char *b) {
    //heap-backed concat so long-lived string vars are not overwritten
    //when the rotating pool wraps (bugreport #4).
    if (!a) a = "";
    if (!b) b = "";
    size_t na = strlen(a), nb = strlen(b);
    char *dst = (char *)malloc(na + nb + 1);
    if (!dst) {
        fprintf(stderr, "rmox: out of memory\n");
        exit(1);
    }
    memcpy(dst, a, na);
    memcpy(dst + na, b, nb);
    dst[na + nb] = 0;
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


//runtime helpers referenced from IR

//float args from IR arrive in the integer register (bits of f32),
//not necessarily in xmm0, so accept uint32 payload.
//print* moved to src/stdlibc/stdio.c (include <stdio>)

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

//iR often lowers abs inline; keep a 64-bit helper for direct calls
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
