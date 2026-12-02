/*
 * rastertobrother145_fast.c
 *
 * Native arm64 CUPS raster filter wrapper for Brother MFC-295CN (and Inkjet09
 * siblings using rastertobrother145).
 *
 * Eliminates multi-minute inter-page stalls on modern macOS by isolating the
 * legacy rastertobrother145 renderer from CUPS USB backchannel/sidechannel
 * polling, PJL USTATUS injection, and SIGALRM status polling loops, while
 * preserving 100% of Brother's color LUTs, ColorSync profiles, halftoning,
 * paper sizes, and HBP output.
 */

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DEFAULT_ORIG_FILTER \
    "/Library/Printers/Brother/Filter/rastertobrother145.bundle/Contents/MacOS/rastertobrother145"
#define IO_BUF_SIZE (64 * 1024)

extern char **environ;

static volatile sig_atomic_t g_child_pid = -1;

static void forward_sigterm(int sig) {
    (void)sig;
    sig_atomic_t pid = g_child_pid;
    if (pid > 0) {
        kill((pid_t)pid, SIGTERM);
    }
}

static double monotonic_seconds(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0.0;
    }
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static int write_all(int fd, const uint8_t *buf, size_t len) {
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static void free_env(char **envp) {
    if (!envp) {
        return;
    }
    for (size_t i = 0; envp[i] != NULL; i++) {
        free(envp[i]);
    }
    free(envp);
}

/*
 * Build a child environment identical to the parent's, except DEVICE_URI is
 * forced to "file:///dev/null" so Brother's _CheckBackChannel() returns -1 and
 * skips all PJL USTATUS/INFO STATUS injection, SIGALRM timers, and
 * cupsBackChannelRead() / sleep() loops.
 */
static char **build_child_env(void) {
    size_t count = 0;
    while (environ && environ[count] != NULL) {
        count++;
    }

    char **child_env = calloc(count + 2, sizeof(char *));
    if (!child_env) {
        return NULL;
    }

    size_t out = 0;
    int replaced_device_uri = 0;
    for (size_t i = 0; i < count; i++) {
        char *dup = NULL;
        if (strncmp(environ[i], "DEVICE_URI=", 11) == 0) {
            if (!replaced_device_uri) {
                dup = strdup("DEVICE_URI=file:///dev/null");
                replaced_device_uri = 1;
            } else {
                continue;
            }
        } else {
            dup = strdup(environ[i]);
        }
        if (!dup) {
            free_env(child_env);
            return NULL;
        }
        child_env[out++] = dup;
    }

    if (!replaced_device_uri) {
        char *dup = strdup("DEVICE_URI=file:///dev/null");
        if (!dup) {
            free_env(child_env);
            return NULL;
        }
        child_env[out++] = dup;
    }
    child_env[out] = NULL;
    return child_env;
}

int main(int argc, char *argv[]) {
    const char *orig_filter = getenv("BROTHER_ORIG_FILTER");
    if (!orig_filter || orig_filter[0] == '\0') {
        orig_filter = DEFAULT_ORIG_FILTER;
    }

    if (access(orig_filter, X_OK) != 0) {
        fprintf(stderr, "ERROR: rastertobrother145-fast: original filter not executable at %s (%s)\n",
                orig_filter, strerror(errno));
        return 1;
    }

    int out_pipe[2];
    if (pipe(out_pipe) != 0) {
        fprintf(stderr, "ERROR: rastertobrother145-fast: pipe() failed: %s\n", strerror(errno));
        return 1;
    }

    char **child_env = build_child_env();
    if (!child_env) {
        fprintf(stderr, "ERROR: rastertobrother145-fast: out of memory building env\n");
        close(out_pipe[0]);
        close(out_pipe[1]);
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = forward_sigterm;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);

    double t_start = monotonic_seconds();

    sigset_t block_set, old_set;
    sigemptyset(&block_set);
    sigaddset(&block_set, SIGTERM);
    sigprocmask(SIG_BLOCK, &block_set, &old_set);

    pid_t pid = fork();
    if (pid < 0) {
        sigprocmask(SIG_SETMASK, &old_set, NULL);
        fprintf(stderr, "ERROR: rastertobrother145-fast: fork() failed: %s\n", strerror(errno));
        close(out_pipe[0]);
        close(out_pipe[1]);
        free_env(child_env);
        return 1;
    }

    if (pid == 0) {
        sigprocmask(SIG_SETMASK, &old_set, NULL);
        /* Child: pipe stdout to parent, close CUPS backchannel (3) and sidechannel (4). */
        close(out_pipe[0]);
        if (dup2(out_pipe[1], STDOUT_FILENO) < 0) {
            _exit(127);
        }
        close(out_pipe[1]);

        close(3);
        close(4);

        /* Build argv with argv[0] = orig_filter */
        char **child_argv = calloc((size_t)argc + 1, sizeof(char *));
        if (!child_argv) {
            _exit(127);
        }
        child_argv[0] = (char *)orig_filter;
        for (int i = 1; i < argc; i++) {
            child_argv[i] = argv[i];
        }
        child_argv[argc] = NULL;

        execve(orig_filter, child_argv, child_env);
        _exit(127);
    }

    /* Parent */
    g_child_pid = (sig_atomic_t)pid;
    sigprocmask(SIG_SETMASK, &old_set, NULL);
    close(out_pipe[1]);
    free_env(child_env);

    uint8_t *buf = malloc(IO_BUF_SIZE);
    if (!buf) {
        fprintf(stderr, "ERROR: rastertobrother145-fast: malloc() failed\n");
        kill(pid, SIGTERM);
        close(out_pipe[0]);
        waitpid(pid, NULL, 0);
        return 1;
    }

    uint64_t total_bytes = 0;
    int write_err = 0;
    for (;;) {
        ssize_t n = read(out_pipe[0], buf, IO_BUF_SIZE);
        if (n > 0) {
            if (write_all(STDOUT_FILENO, buf, (size_t)n) != 0) {
                fprintf(stderr, "ERROR: rastertobrother145-fast: write to CUPS stdout failed: %s\n",
                        strerror(errno));
                write_err = 1;
                kill(pid, SIGTERM);
                break;
            }
            total_bytes += (uint64_t)n;
        } else if (n == 0) {
            break;
        } else {
            if (errno == EINTR) {
                continue;
            }
            fprintf(stderr, "ERROR: rastertobrother145-fast: read from child pipe failed: %s\n",
                    strerror(errno));
            write_err = 1;
            break;
        }
    }

    free(buf);
    close(out_pipe[0]);

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            break;
        }
    }
    g_child_pid = -1;

    double elapsed = monotonic_seconds() - t_start;
    fprintf(stderr, "DEBUG: rastertobrother145-fast: transferred %llu bytes in %.3fs\n",
            (unsigned long long)total_bytes, elapsed);

    if (write_err) {
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        return 128 + WTERMSIG(status);
    }
    return 1;
}
