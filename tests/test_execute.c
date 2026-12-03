#if defined(__APPLE__)
#define _DARWIN_C_SOURCE 1
#endif
#include "shell.h"
#include "faults.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>

static size_t checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)

static int open_descriptors(void)
{
    int count = 0;
    for (int descriptor = 0; descriptor < 256; ++descriptor)
        if (fcntl(descriptor, F_GETFD) >= 0) ++count;
    return count;
}

static void check_reaped(void)
{
    int status;
    errno = 0;
    CHECK(waitpid(-1, &status, WNOHANG) == -1);
    CHECK(errno == ECHILD);
}

static int execute(const char *source)
{
    ShPipeline pipeline;
    char error[128];
    int should_exit = 0;
    CHECK(sh_parse(source, &pipeline, error, sizeof(error)) == 0);
    return sh_execute(&pipeline, 0, &should_exit);
}

int main(int argc, char **argv)
{
    CHECK(argc == 2);
    /* Deadline also bounds a regression in the reaping code under test. */
    alarm(10);
    char command[SH_MAX_LINE + 1];
    char directory[] = "build/execute-fixtures-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);
    char input[256], output[256];
    CHECK(snprintf(input, sizeof(input), "%s/input", directory) > 0);
    CHECK(snprintf(output, sizeof(output), "%s/output", directory) > 0);
    int fixture = open(input, O_CREAT | O_EXCL | O_WRONLY, 0600);
    CHECK(fixture >= 0);
    CHECK(write(fixture, "fixture\n", 8) == 8);
    CHECK(close(fixture) == 0);
    int baseline = open_descriptors();

    sh_faults_reset(2, 0, 0, 0);
    CHECK(snprintf(command, sizeof(command), "\"%s\" wait | /bin/cat", argv[1]) > 0);
    CHECK(execute(command) == 1);
    check_reaped();
    CHECK(open_descriptors() == baseline);

    sh_faults_reset(1, 0, 0, 0);
    CHECK(execute("/bin/cat | /bin/cat") == 1);
    check_reaped();
    CHECK(open_descriptors() == baseline);

    sh_faults_reset(0, 2, 0, 0);
    CHECK(execute("/bin/cat | /bin/cat | /bin/cat") == 1);
    check_reaped();
    CHECK(open_descriptors() == baseline);

    sh_faults_reset(0, 0, 0, 2);
    CHECK(snprintf(command, sizeof(command), "/bin/cat < %s > %s", input, output) > 0);
    CHECK(execute(command) == 1);
    check_reaped();
    CHECK(open_descriptors() == baseline);
    CHECK(access(output, F_OK) == -1);

    /* A failed parent-builtin dup2 must restore stdout and close saved copies. */
    sh_faults_reset(0, 0, 1, 0);
    CHECK(snprintf(command, sizeof(command), "pwd > %s", output) > 0);
    CHECK(execute(command) == 1);
    CHECK(open_descriptors() == baseline);
    struct stat metadata;
    CHECK(stat(output, &metadata) == 0);
    CHECK(metadata.st_size == 0);
    CHECK(unlink(output) == 0);

    /* Child-side dup2 failure is reaped and becomes status 126. */
    sh_faults_reset(0, 0, 1, 0);
    CHECK(snprintf(command, sizeof(command), "/bin/cat < %s", input) > 0);
    CHECK(execute(command) == 126);
    check_reaped();
    CHECK(open_descriptors() == baseline);

    sh_faults_reset(0, 0, 0, 0);
    CHECK(snprintf(command, sizeof(command), "\"%s\" exit 9", argv[1]) > 0);
    CHECK(execute(command) == 9);
    check_reaped();
    CHECK(open_descriptors() == baseline);
    CHECK(unlink(input) == 0);
    CHECK(rmdir(directory) == 0);
    alarm(0);
    printf("executor fault checks: %zu passed\n", checks);
    return 0;
}
