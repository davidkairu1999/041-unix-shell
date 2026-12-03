#ifndef PROJECT100_TEST_FAULTS_H
#define PROJECT100_TEST_FAULTS_H

#include <fcntl.h>
#include <sys/types.h>
#include <unistd.h>

/* Zero disables a failure; otherwise fail exactly that one-based call. */
void sh_faults_reset(int fork_at, int pipe_at, int dup2_at, int open_at);
pid_t sh_test_fork(void);
int sh_test_pipe(int descriptors[2]);
int sh_test_dup2(int source, int destination);
int sh_test_open(const char *path, int flags, ...);

/* Define after system headers to preserve macOS syscall symbol declarations. */
#ifdef P100_FAULT_WRAP
#define fork sh_test_fork
#define pipe sh_test_pipe
#define dup2 sh_test_dup2
#define open sh_test_open
#endif
#endif
