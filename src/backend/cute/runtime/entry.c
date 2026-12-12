//entry.c
//native process entry helpers for experimental -native binaries
//when linking without full crt, a small assembly stub can call ncg_rt_main_wrap

#include <stdint.h>

extern int main(int argc, char **argv);

//optional argc/argv capture used by startup.c
void ncg_rt_set_args(int argc, char **argv);

int ncg_rt_main_wrap(long argc, char **argv, char **envp) {
    (void)envp;
    ncg_rt_set_args((int)argc, argv);
    return main((int)argc, argv);
}

//syscall exit for freestanding experiments (linux x86-64)
void ncg_rt_exit(int code) {
    long c = (long)code;
    __asm__ volatile(
        "mov $60, %%rax\n"
        "mov %0, %%rdi\n"
        "syscall\n"
        :
        : "r"(c)
        : "rax", "rdi", "rcx", "r11", "memory");
}
