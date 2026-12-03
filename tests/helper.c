#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Synthetic child executable: never inspects files, networks, or other processes. */
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    if (strcmp(argv[1], "args") == 0) {
        for (int i = 2; i < argc; ++i) printf("[%s]\n", argv[i]);
        return 0;
    }
    if (strcmp(argv[1], "emit") == 0 && argc == 3) {
        puts(argv[2]);
        return 0;
    }
    if (strcmp(argv[1], "exit") == 0 && argc == 3) return atoi(argv[2]);
    if (strcmp(argv[1], "signal") == 0) {
        raise(SIGTERM);
        return 1;
    }
    if (strcmp(argv[1], "flood") == 0) {
        for (size_t i = 0; i < 131072; ++i) {
            if (putchar('x') == EOF) return 1;
        }
        return fflush(stdout) == 0 ? 0 : 1;
    }
    if (strcmp(argv[1], "wait") == 0) {
        puts("READY");
        fflush(stdout);
        for (;;) pause();
    }
    if (strcmp(argv[1], "fds") == 0) {
        /* Only descriptors in this owned test child are inspected. */
        for (int fd = 3; fd < 256; ++fd) {
            errno = 0;
            if (fcntl(fd, F_GETFD) >= 0 || errno != EBADF) {
                printf("inherited-fd:%d\n", fd);
                return 1;
            }
        }
        puts("clean");
        return 0;
    }
    return 2;
}
