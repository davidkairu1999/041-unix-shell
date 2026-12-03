#define _POSIX_C_SOURCE 200809L
#include "shell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MAX_SCRIPT_LINES 10000U

static void interrupt_handler(int signo)
{
    (void)signo;
    sh_interrupted = 1;
}

static int execute_line(const char *line, int previous, int *should_exit)
{
    ShPipeline pipeline;
    char error[128];
    if (sh_parse(line, &pipeline, error, sizeof(error)) != 0) {
        fprintf(stderr, "syntax: %s\n", error);
        return 2;
    }
    return sh_execute(&pipeline, previous, should_exit);
}

/* 0 EOF, 1 line, 2 invalid line, 3 interrupt, -1 read failure. */
static int read_line(FILE *input, char line[SH_MAX_LINE + 1])
{
    size_t used = 0;
    int invalid = 0, any = 0;
    for (;;) {
        if (sh_interrupted) return 3;
        errno = 0;
        int byte = fgetc(input);
        if (byte == EOF) {
            if (ferror(input)) {
                if (errno == EINTR) { clearerr(input); return 3; }
                return -1;
            }
            if (!any) return 0;
            break;
        }
        any = 1;
        if (byte == '\n') break;
        if (byte == 0 || (byte < 32 && byte != '\t' && byte != '\r')) invalid = 1;
        if (used == SH_MAX_LINE) invalid = 1;
        else line[used++] = (char)byte;
    }
    line[used] = '\0';
    return invalid ? 2 : 1;
}

int main(int argc, char **argv)
{
    struct sigaction action;
    FILE *input = stdin;
    int status = 0, should_exit = 0, interactive = 0;
    memset(&action, 0, sizeof(action));
    action.sa_handler = interrupt_handler;
    (void)sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0) { perror("sigaction"); return 1; }
    action.sa_handler = SIG_IGN;
    if (sigaction(SIGQUIT, &action, NULL) != 0 || sigaction(SIGPIPE, &action, NULL) != 0) {
        perror("sigaction"); return 1;
    }
    if (argc == 3 && strcmp(argv[1], "-c") == 0)
        return execute_line(argv[2], 0, &should_exit);
    if (argc == 3 && strcmp(argv[1], "--script") == 0) {
        input = fopen(argv[2], "r");
        if (input == NULL) { perror("script"); return 1; }
        if (fcntl(fileno(input), F_SETFD, FD_CLOEXEC) < 0) {
            perror("script descriptor"); (void)fclose(input); return 1;
        }
    } else if (argc != 1) {
        fprintf(stderr, "usage: p100sh [-c COMMAND | --script FILE]\n");
        return 2;
    } else interactive = isatty(STDIN_FILENO);
    /* Avoid buffering script input that a foreground child may also read. */
    (void)setvbuf(input, NULL, _IONBF, 0);
    unsigned lines = 0;
    while (!should_exit) {
        char line[SH_MAX_LINE + 1];
        if (interactive) { (void)fputs("p100sh> ", stdout); (void)fflush(stdout); }
        int read_status = read_line(input, line);
        if (read_status == 0) break;
        if (read_status == -1) { perror("read command"); status = 1; break; }
        if (read_status == 3 || sh_interrupted) {
            sh_interrupted = 0;
            status = 130;
            if (interactive) (void)putchar('\n');
            continue;
        }
        if (!interactive && ++lines > MAX_SCRIPT_LINES) {
            fprintf(stderr, "script: more than %u lines\n", MAX_SCRIPT_LINES);
            status = 2;
            break;
        }
        if (read_status == 2) {
            fprintf(stderr, "syntax: oversized line or unsupported control byte\n");
            status = 2;
            continue;
        }
        status = execute_line(line, status, &should_exit);
    }
    if (input != stdin && fclose(input) != 0) { perror("close script"); status = 1; }
    return status;
}
