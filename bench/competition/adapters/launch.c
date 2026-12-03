// A small resident parent keeps Python's corpus buffers out of child peak RSS.
#define _GNU_SOURCE
#include <spawn.h>
#include <stdio.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
extern char **environ;

static long long now(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}
int main(int argc, char **argv) {
    if (argc < 2) return 2;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO, STDERR_FILENO);
    char line[16];
    while (fgets(line, sizeof(line), stdin)) {
        pid_t pid;
        struct rusage usage;
        int status;
        long long begin = now();
        if (posix_spawnp(&pid, argv[1], &actions, NULL, argv+1, environ)) return 3;
        if (wait4(pid, &status, 0, &usage) < 0) return 4;
        long long ns = now() - begin;
        long long cpu = (usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) * 1000000000LL +
                        (usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) * 1000LL;
        printf("%d %lld %lld %ld\n", WIFEXITED(status) ? WEXITSTATUS(status) : -1, ns, cpu, usage.ru_maxrss);
        fflush(stdout);
    }
    posix_spawn_file_actions_destroy(&actions);
    return 0;
}
