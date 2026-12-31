#define _GNU_SOURCE
#include "n2t_platform.h"

#ifdef __linux__
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

int n2t_plat_disable_core_dumps(void)
{
    return prctl(PR_SET_DUMPABLE, 0L) < 0 ? -errno : 0;
}

int n2t_plat_process_cwd(int64_t pid, char *out, size_t cap)
{
    if (pid <= 0 || pid > INT_MAX || !out)
        return -EINVAL;
    char path[64], cwd[PATH_MAX];
    snprintf(path, sizeof path, "/proc/%d/cwd", (int)pid);
    ssize_t n = readlink(path, cwd, sizeof cwd);
    if (n < 0)
        return -errno;
    if ((size_t)n == sizeof cwd || (size_t)n >= cap)
        return -ERANGE;
    memcpy(out, cwd, n);
    out[n] = 0;
    return 0;
}

int n2t_plat_process_name(int64_t pid, char *out, size_t cap)
{
    if (pid <= 0 || pid > INT_MAX || !out)
        return -EINVAL;
    char path[64], name[64];
    snprintf(path, sizeof path, "/proc/%d/comm", (int)pid);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return -errno;
    ssize_t n = read(fd, name, sizeof name);
    int error = errno;
    close(fd);
    if (n < 0)
        return -error;
    if ((size_t)n == sizeof name)
        return -ERANGE;
    if (n && name[n - 1] == '\n')
        --n;
    if ((size_t)n >= cap)
        return -ERANGE;
    memcpy(out, name, n);
    out[n] = 0;
    return 0;
}
#endif
