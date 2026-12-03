#define _POSIX_C_SOURCE 200809L
#include "shell.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

volatile sig_atomic_t sh_interrupted = 0;

static void child_changed(int signo)
{
    (void)signo;
}

static int builtin(const ShCommand *c)
{
    return strcmp(c->argv[0], "cd") == 0 || strcmp(c->argv[0], "pwd") == 0 ||
           strcmp(c->argv[0], "exit") == 0 || strcmp(c->argv[0], "help") == 0;
}

static int run_builtin(const ShCommand *c, int previous_status, int *should_exit)
{
    if (strcmp(c->argv[0], "cd") == 0) {
        if (c->argc != 2) { fprintf(stderr, "cd: expected one directory\n"); return 2; }
        if (chdir(c->argv[1]) != 0) { perror("cd"); return 1; }
    } else if (strcmp(c->argv[0], "pwd") == 0) {
        char cwd[SH_MAX_LINE + 1];
        if (c->argc != 1) { fprintf(stderr, "pwd: no arguments accepted\n"); return 2; }
        if (getcwd(cwd, sizeof(cwd)) == NULL) { perror("pwd"); return 1; }
        if (puts(cwd) == EOF) return 1;
    } else if (strcmp(c->argv[0], "help") == 0) {
        if (c->argc != 1) { fprintf(stderr, "help: no arguments accepted\n"); return 2; }
        if (puts("p100sh: cd DIRECTORY | pwd | exit [0..255] | help\n"
                 "Foreground commands, quotes, escaping, pipelines, < input, > new-output.\n"
                 "No expansion, append, background jobs, or command substitution.") == EOF) return 1;
    } else {
        unsigned value = 0;
        if (c->argc > 2) { fprintf(stderr, "exit: expected at most one status\n"); return 2; }
        if (c->argc == 2) {
            const char *p = c->argv[1];
            if (*p == '\0') { fprintf(stderr, "exit: invalid status\n"); return 2; }
            for (; *p != '\0'; ++p) {
                if (*p < '0' || *p > '9' || value > 25) {
                    fprintf(stderr, "exit: invalid status\n"); return 2;
                }
                value = value * 10 + (unsigned)(*p - '0');
                if (value > 255) { fprintf(stderr, "exit: invalid status\n"); return 2; }
            }
        } else value = (unsigned)previous_status;
        *should_exit = 1;
        return (int)value;
    }
    return 0;
}

/* Keep every owned descriptor away from 0/1/2 so dup2 cannot invalidate it. */
static int private_fd(int fd)
{
    if (fd < 0) return -1;
    if (fd < 3) {
        int moved = fcntl(fd, F_DUPFD_CLOEXEC, 3);
        int saved = errno;
        (void)close(fd);
        errno = saved;
        return moved;
    }
    if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1) {
        int saved = errno;
        (void)close(fd);
        errno = saved;
        return -1;
    }
    return fd;
}

static int duplicate(int from, int to)
{
    int result;
    do result = dup2(from, to); while (result < 0 && errno == EINTR);
    return result;
}

static void close_all(int pipes[SH_MAX_COMMANDS - 1][2], int inputs[SH_MAX_COMMANDS],
                      int outputs[SH_MAX_COMMANDS])
{
    for (size_t i = 0; i < SH_MAX_COMMANDS - 1; ++i)
        for (size_t j = 0; j < 2; ++j)
            if (pipes[i][j] >= 0) (void)close(pipes[i][j]);
    for (size_t i = 0; i < SH_MAX_COMMANDS; ++i) {
        if (inputs[i] >= 0) (void)close(inputs[i]);
        if (outputs[i] >= 0) (void)close(outputs[i]);
    }
}

static void stop_and_reap(pid_t children[SH_MAX_COMMANDS], size_t count)
{
    for (size_t i = 0; i < count; ++i) if (children[i] > 0) (void)kill(children[i], SIGKILL);
    for (size_t i = 0; i < count; ++i) {
        int status;
        while (waitpid(children[i], &status, 0) < 0 && errno == EINTR) { }
    }
}

static int parent_builtin(const ShCommand *c, int input, int output, int previous, int *should_exit)
{
    int saved_in = -1, saved_out = -1, result = 1;
    if (fflush(stdout) == EOF) { clearerr(stdout); return 1; }
    if (input >= 0) {
        saved_in = fcntl(STDIN_FILENO, F_DUPFD_CLOEXEC, 3);
        if (saved_in < 0) { perror("save stdin"); goto restore; }
        if (duplicate(input, STDIN_FILENO) < 0) { perror("redirect stdin"); goto restore; }
    }
    if (output >= 0) {
        saved_out = fcntl(STDOUT_FILENO, F_DUPFD_CLOEXEC, 3);
        if (saved_out < 0) { perror("save stdout"); goto restore; }
        if (duplicate(output, STDOUT_FILENO) < 0) { perror("redirect stdout"); goto restore; }
    }
    result = run_builtin(c, previous, should_exit);
    if (fflush(stdout) == EOF) result = 1;
restore:
    if (saved_in >= 0) {
        if (duplicate(saved_in, STDIN_FILENO) < 0) { perror("restore stdin"); *should_exit = 1; result = 1; }
        (void)close(saved_in);
    }
    if (saved_out >= 0) {
        if (duplicate(saved_out, STDOUT_FILENO) < 0) { perror("restore stdout"); *should_exit = 1; result = 1; }
        (void)close(saved_out);
    }
    clearerr(stdout);
    return result;
}

int sh_execute(ShPipeline *pipeline, int previous_status, int *should_exit)
{
    int pipes[SH_MAX_COMMANDS - 1][2];
    int inputs[SH_MAX_COMMANDS], outputs[SH_MAX_COMMANDS];
    pid_t children[SH_MAX_COMMANDS] = {0};
    sigset_t blocked, previous_mask, wait_mask;
    struct sigaction child_action, previous_child_action;
    size_t launched = 0;
    int result = 1;
    if (pipeline->count == 0) return previous_status;
    for (size_t i = 0; i < SH_MAX_COMMANDS - 1; ++i) pipes[i][0] = pipes[i][1] = -1;
    for (size_t i = 0; i < SH_MAX_COMMANDS; ++i) inputs[i] = outputs[i] = -1;
    for (size_t i = 0; i < pipeline->count; ++i) {
        const ShCommand *c = &pipeline->commands[i];
        if (c->input != NULL) {
            inputs[i] = private_fd(open(c->input, O_RDONLY));
            if (inputs[i] < 0) { perror("input redirection"); goto cleanup; }
        }
        if (c->output != NULL) {
            outputs[i] = private_fd(open(c->output, O_WRONLY | O_CREAT | O_EXCL, 0600));
            if (outputs[i] < 0) { perror("output redirection"); goto cleanup; }
        }
    }
    if (pipeline->count == 1 && builtin(&pipeline->commands[0])) {
        result = parent_builtin(&pipeline->commands[0], inputs[0], outputs[0], previous_status, should_exit);
        goto cleanup;
    }
    for (size_t i = 0; i + 1 < pipeline->count; ++i) {
        if (pipe(pipes[i]) != 0) { perror("pipe"); goto cleanup; }
        pipes[i][0] = private_fd(pipes[i][0]);
        pipes[i][1] = private_fd(pipes[i][1]);
        if (pipes[i][0] < 0 || pipes[i][1] < 0) { perror("pipe descriptor"); goto cleanup; }
    }
    (void)sigemptyset(&blocked);
    (void)sigaddset(&blocked, SIGINT);
    (void)sigaddset(&blocked, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &blocked, &previous_mask) < 0) { perror("sigprocmask"); goto cleanup; }
    memset(&child_action, 0, sizeof(child_action));
    child_action.sa_handler = child_changed;
    (void)sigemptyset(&child_action.sa_mask);
    if (sigaction(SIGCHLD, &child_action, &previous_child_action) < 0) {
        perror("sigaction SIGCHLD");
        (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
        goto cleanup;
    }
    (void)fflush(NULL);
    for (size_t i = 0; i < pipeline->count; ++i) {
        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            stop_and_reap(children, launched);
            (void)sigaction(SIGCHLD, &previous_child_action, NULL);
            (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
            goto cleanup;
        }
        if (pid == 0) {
            struct sigaction action;
            memset(&action, 0, sizeof(action));
            action.sa_handler = SIG_DFL;
            (void)sigemptyset(&action.sa_mask);
            (void)sigaction(SIGINT, &action, NULL);
            (void)sigaction(SIGQUIT, &action, NULL);
            (void)sigaction(SIGPIPE, &action, NULL);
            (void)sigaction(SIGCHLD, &action, NULL);
            (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
            int in = inputs[i] >= 0 ? inputs[i] : i > 0 ? pipes[i - 1][0] : -1;
            int out = outputs[i] >= 0 ? outputs[i] : i + 1 < pipeline->count ? pipes[i][1] : -1;
            if ((in >= 0 && duplicate(in, STDIN_FILENO) < 0) ||
                (out >= 0 && duplicate(out, STDOUT_FILENO) < 0)) {
                perror("dup2"); _exit(126);
            }
            close_all(pipes, inputs, outputs);
            if (builtin(&pipeline->commands[i])) {
                int ignored = 0;
                int status = run_builtin(&pipeline->commands[i], previous_status, &ignored);
                if (fflush(stdout) == EOF) status = 1;
                _exit(status);
            }
            execvp(pipeline->commands[i].argv[0], pipeline->commands[i].argv);
            int status = errno == ENOENT ? 127 : 126;
            perror(pipeline->commands[i].argv[0]);
            _exit(status);
        }
        children[launched++] = pid;
    }
    close_all(pipes, inputs, outputs);
    wait_mask = previous_mask;
    (void)sigdelset(&wait_mask, SIGINT);
    (void)sigdelset(&wait_mask, SIGCHLD);
    result = 0;
    for (size_t i = 0; i < launched; ++i) {
        int status = 0;
        pid_t waited;
        for (;;) {
            if (sh_interrupted) {
                sh_interrupted = 0;
                for (size_t j = i; j < launched; ++j) (void)kill(children[j], SIGINT);
            }
            /* Blocked signals make the check-and-sleep transition atomic. */
            waited = waitpid(children[i], &status, WNOHANG);
            if (waited == 0) { (void)sigsuspend(&wait_mask); continue; }
            if (waited < 0 && errno == EINTR) continue;
            break;
        }
        if (waited < 0) { perror("waitpid"); result = 1; }
        else if (i + 1 == launched)
            result = WIFEXITED(status) ? WEXITSTATUS(status) : WIFSIGNALED(status) ? 128 + WTERMSIG(status) : 1;
    }
    /* A child can exit before sigsuspend runs. Consume an already-pending
       foreground interrupt while blocked so it cannot cancel the next line. */
    sigset_t pending, interrupt_only;
    (void)sigemptyset(&interrupt_only);
    (void)sigaddset(&interrupt_only, SIGINT);
    if (sigpending(&pending) == 0 && sigismember(&pending, SIGINT) == 1) {
        int received;
        int error = sigwait(&interrupt_only, &received);
        if (error != 0) { fprintf(stderr, "sigwait: %s\n", strerror(error)); result = 1; }
    }
    sh_interrupted = 0;
    (void)sigaction(SIGCHLD, &previous_child_action, NULL);
    (void)sigprocmask(SIG_SETMASK, &previous_mask, NULL);
    return result;
cleanup:
    close_all(pipes, inputs, outputs);
    return result;
}
