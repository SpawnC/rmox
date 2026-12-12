//options.c
#include <string.h>
#include <stdlib.h>

typedef struct NcgOptions {
    int opt_level;
    int verbose;
    int pic;
    int frame_pointer;
    int native;
    int dump_asm;
    char *output_path;
} NcgOptions;

void ncg_options_init(NcgOptions *o) {
    if (!o) return;
    memset(o, 0, sizeof(*o));
    o->opt_level = 1;
    o->frame_pointer = 1;
    o->pic = 1;
    o->native = 0;
}

void ncg_options_set_opt(NcgOptions *o, int level) {
    if (!o) return;
    if (level < 0) level = 0;
    if (level > 3) level = 3;
    o->opt_level = level;
}

void ncg_options_set_native(NcgOptions *o, int on) {
    if (o) o->native = on ? 1 : 0;
}

void ncg_options_set_output(NcgOptions *o, const char *path) {
    if (!o) return;
    free(o->output_path);
    o->output_path = 0;
    if (!path) return;
    size_t n = strlen(path) + 1;
    o->output_path = (char *)malloc(n);
    if (o->output_path) memcpy(o->output_path, path, n);
}

void ncg_options_free(NcgOptions *o) {
    if (!o) return;
    free(o->output_path);
    memset(o, 0, sizeof(*o));
}
