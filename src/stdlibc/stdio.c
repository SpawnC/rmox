//stdio.c
//optional i/o: linked when include <stdio> or the object has unresolved print*
#include <stdio.h>
#include <stdint.h>
#include <string.h>

void print(const char *s) {
    if (!s) return;
    fputs(s, stdout);
    fflush(stdout);
}

void print_int(int64_t v) {
    printf("%lld", (long long)v);
    fflush(stdout);
}

void print_uint(uint64_t v) {
    printf("%llu", (unsigned long long)v);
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

void print_float(uint32_t bits) {
    float f;
    memcpy(&f, &bits, sizeof(f));
    if (f != f) {
        fputs("nan", stdout);
    } else {
        printf("%g", (double)f);
    }
    fflush(stdout);
}
