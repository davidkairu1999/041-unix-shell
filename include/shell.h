#ifndef PROJECT100_SHELL_H
#define PROJECT100_SHELL_H

#include <signal.h>
#include <stddef.h>

#define SH_MAX_LINE 4096
#define SH_MAX_ARGS 32
#define SH_MAX_COMMANDS 8
#define SH_MAX_TOKENS 128

typedef struct {
    char *argv[SH_MAX_ARGS + 1];
    size_t argc;
    char *input;
    char *output;
} ShCommand;

/* All strings point into storage; do not copy a parsed pipeline by value. */
typedef struct {
    ShCommand commands[SH_MAX_COMMANDS];
    size_t count;
    char storage[SH_MAX_LINE + 1];
} ShPipeline;

extern volatile sig_atomic_t sh_interrupted;
int sh_parse(const char *line, ShPipeline *out, char *error, size_t error_size);
int sh_execute(ShPipeline *pipeline, int previous_status, int *should_exit);

#endif
