#define _GNU_SOURCE
#include "n2t_platform.h"

#ifdef __linux__
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int n2t_plat_child_session_cwd(int64_t parent_pid, char *dir, size_t cap)
{
    if (parent_pid <= 0 || parent_pid > INT_MAX || !dir)
        return -EINVAL;
    if (!cap)
        return -ERANGE;

    char path[80];
    snprintf(path, sizeof path, "/proc/%d/task/%d/children", (int)parent_pid, (int)parent_pid);
    FILE *children = fopen(path, "re");
    if (!children)
        return -errno;
    int pid;
    int count = fscanf(children, "%d", &pid);
    int error = count != 1 && ferror(children) ? errno : 0;
    fclose(children);
    if (count != 1)
        return error ? -error : -ENOENT;

    pid_t sid = getsid(pid);
    if (sid < 0)
        return -errno;
    if (sid != pid)
        return -ENOENT;

    char resolved[PATH_MAX];
    snprintf(path, sizeof path, "/proc/%d/cwd", pid);
    if (!realpath(path, resolved))
        return -errno;
    size_t len = strlen(resolved) + 1;
    if (len > cap)
        return -ERANGE;
    memcpy(dir, resolved, len);
    return 0;
}
#endif
