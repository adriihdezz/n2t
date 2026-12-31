#define _POSIX_C_SOURCE 200809L
#include "n2t_platform.h"
#include "platform_internal.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifndef N2T_HAVE_TERMUX
static int read_release(FILE *file, char **id, char **version)
{
    char *line = NULL;
    size_t cap = 0;
    ssize_t n;
    while ((n = getline(&line, &cap, file)) >= 0) {
        char **field;
        if (!strncmp(line, "ID=", 3))
            field = id;
        else if (!strncmp(line, "VERSION_ID=", 11))
            field = version;
        else
            continue;

        if (line[n - 1] == '\n')
            line[--n] = 0;
        char *value = strchr(line, '=') + 1;
        if (line + n - value >= 2 && *value == '"' && line[n - 1] == '"') {
            ++value;
            line[--n] = 0;
        }
        if (strspn(value, "abcdefghijklmnopqrstuvwxyz0123456789._-") != (size_t)(line + n - value))
            continue;
        free(*field);
        *field = strdup(value);
        if (!*field) {
            free(line);
            return -ENOMEM;
        }
    }
    free(line);
    return 0;
}
#endif

int n2t_plat_os_description(const char *sysname, char *out, size_t cap)
{
    if (!sysname || !out)
        return -EINVAL;
#ifdef N2T_HAVE_TERMUX
    int n = snprintf(out, cap, "Android (%s)", sysname);
#else
    char *id = NULL, *version = NULL;
    FILE *file = fopen("/etc/os-release", "r");
    int rc = 0;
    if (file) {
        rc = read_release(file, &id, &version);
        fclose(file);
    }
    int n = id && *id
        ? snprintf(out, cap, "%s (%s%s%s)", sysname, id, version && *version ? " " : "",
                   version ? version : "")
        : snprintf(out, cap, "%s", sysname);
    free(id);
    free(version);
    if (rc)
        return rc;
#endif
    return n < 0 || (size_t)n >= cap ? -ERANGE : 0;
}

int n2t_plat_open_url(const char *url)
{
#ifdef N2T_URL_NEEDS_DISPLAY
    const char *wayland = getenv("WAYLAND_DISPLAY"), *x11 = getenv("DISPLAY");
    if ((!wayland || !*wayland) && (!x11 || !*x11))
        return -ENOTSUP;
#endif
    if (!url)
        return 0;
    if (!*url || *url == '-')
        return -EINVAL;

    pid_t pid = fork();
    if (pid < 0)
        return -errno;
    if (!pid) {
        signal(SIGPIPE, SIG_DFL);
        if (!n2t_plat_prepare_exec_fds(3))
            execlp(N2T_URL_OPENER, N2T_URL_OPENER, url, (char *)NULL);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0)
        if (errno != EINTR)
            return -errno;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -EIO;
}
