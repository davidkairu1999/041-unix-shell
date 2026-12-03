#include "faults.h"
#include <errno.h>
#include <stdarg.h>

static int fork_fail, pipe_fail, dup2_fail, open_fail;
static int fork_calls, pipe_calls, dup2_calls, open_calls;

void sh_faults_reset(int fork_at, int pipe_at, int dup2_at, int open_at)
{
    fork_fail = fork_at; pipe_fail = pipe_at;
    dup2_fail = dup2_at; open_fail = open_at;
    fork_calls = pipe_calls = dup2_calls = open_calls = 0;
}

pid_t sh_test_fork(void)
{
    if (++fork_calls == fork_fail) { errno = EAGAIN; return -1; }
    return fork();
}

int sh_test_pipe(int descriptors[2])
{
    if (++pipe_calls == pipe_fail) { errno = EMFILE; return -1; }
    return pipe(descriptors);
}

int sh_test_dup2(int source, int destination)
{
    if (++dup2_calls == dup2_fail) { errno = EBADF; return -1; }
    return dup2(source, destination);
}

int sh_test_open(const char *path, int flags, ...)
{
    mode_t mode = 0;
    if ((flags & O_CREAT) != 0) {
        va_list arguments;
        va_start(arguments, flags);
        mode = (mode_t)va_arg(arguments, int);
        va_end(arguments);
    }
    if (++open_calls == open_fail) { errno = EACCES; return -1; }
    return (flags & O_CREAT) != 0 ? open(path, flags, mode) : open(path, flags);
}
