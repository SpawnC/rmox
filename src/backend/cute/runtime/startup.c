//startup.c
//stores process arguments for optional runtime queries from generated code

static int ncg_rt_argc;
static char **ncg_rt_argv;
static char **ncg_rt_envp;

void ncg_rt_set_args(int argc, char **argv) {
    ncg_rt_argc = argc;
    ncg_rt_argv = argv;
}

void ncg_rt_set_envp(char **envp) {
    ncg_rt_envp = envp;
}

int ncg_rt_argc_get(void) {
    return ncg_rt_argc;
}

char **ncg_rt_argv_get(void) {
    return ncg_rt_argv;
}

char **ncg_rt_envp_get(void) {
    return ncg_rt_envp;
}

const char *ncg_rt_arg(int i) {
    if (i < 0 || i >= ncg_rt_argc || !ncg_rt_argv) return 0;
    return ncg_rt_argv[i];
}
