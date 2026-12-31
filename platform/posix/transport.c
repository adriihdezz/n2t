#define _POSIX_C_SOURCE 200809L
#include "n2t_platform.h"
#include "platform_internal.h"

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/un.h>
#include <unistd.h>

extern char **environ;

int n2t_plat_default_socket_path(char *out, size_t cap)
{
    if (!out) return -EINVAL;
    const char *dir = getenv("XDG_RUNTIME_DIR");
#ifdef N2T_HAVE_SOCKET_FALLBACK_DIR
    char prefix_tmp[PATH_MAX];
    if (!dir || !*dir)
        dir = n2t_socket_fallback_dir(prefix_tmp);
#endif
    size_t limit = sizeof(((struct sockaddr_un *)0)->sun_path);
    if (cap > limit) cap = limit;
    int n = dir && *dir
        ? snprintf(out, cap, "%s%sn2t.sock", dir, dir[strlen(dir) - 1] == '/' ? "" : "/")
        : snprintf(out, cap, "/tmp/n2t-%lu.sock", (unsigned long)getuid());
    return n < 0 || (size_t)n >= cap ? -ENAMETOOLONG : 0;
}

#ifndef N2T_HAVE_SSH_RESOLVER
int n2t_plat_resolve_ssh(char *path, size_t cap)
{
    if (!path || !cap)
        return -EINVAL;
    *path = '\0';
    return 0;
}
#endif

int n2t_plat_spawn_ssh(const char *path, char *const argv[], const int in[2],
                       const int out[2], int64_t *child)
{
    if (!path || !argv || !argv[0] || !in || !out || !child)
        return -EINVAL;
    posix_spawn_file_actions_t actions;
    int error = posix_spawn_file_actions_init(&actions);
    if (error)
        return -error;
    error = posix_spawn_file_actions_adddup2(&actions, in[0], STDIN_FILENO);
    if (!error)
        error = posix_spawn_file_actions_adddup2(&actions, out[1], STDOUT_FILENO);
    for (int i = 0; !error && i < 2; ++i) {
        error = posix_spawn_file_actions_addclose(&actions, in[i]);
        if (!error)
            error = posix_spawn_file_actions_addclose(&actions, out[i]);
    }
    pid_t pid;
    if (!error)
        error = *path ? posix_spawn(&pid, path, &actions, NULL, argv, environ)
                      : posix_spawnp(&pid, argv[0], &actions, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&actions);
    if (error)
        return -error;
    *child = pid;
    return 0;
}

static int valid_child(int64_t child)
{
    if (child <= 0 || child > INT_MAX || (pid_t)child != child) {
        errno = EINVAL;
        return 0;
    }
    return 1;
}

int n2t_plat_watch_child(int64_t child)
{
    if (!valid_child(child))
        return -1;
#ifdef N2T_HAVE_CHILD_WATCH
    return n2t_open_child_watch((int)child);
#else
    errno = ENOTSUP;
    return -1;
#endif
}

int n2t_plat_signal_child(int64_t child, int watch_fd, int sig)
{
    if (!valid_child(child))
        return -1;
    if (watch_fd >= 0) {
#ifdef N2T_HAVE_CHILD_WATCH
        return n2t_signal_child_watch(watch_fd, sig);
#else
        errno = ENOTSUP;
        return -1;
#endif
    }
    struct sigaction action;
    if (sigaction(SIGCHLD, NULL, &action) < 0)
        return -1;
    if (action.sa_handler == SIG_IGN || (action.sa_flags & SA_NOCLDWAIT)) {
        errno = ENOTSUP;
        return -1;
    }
    return kill((pid_t)child, sig);
}
