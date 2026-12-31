#include "n2t_platform.h"

#if defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>

int n2t_plat_prepare_exec_fds(int first)
{
    if (first < 0)
        return -EINVAL;
#if defined(__FreeBSD__) && defined(CLOSE_RANGE_CLOEXEC)
    return close_range((unsigned)first, UINT_MAX, CLOSE_RANGE_CLOEXEC) < 0 ? -errno : 0;
#elif defined(F_MAXFD)
    int last = fcntl(0, F_MAXFD);
    if (last < 0)
        return -errno;
    for (int fd = last; fd >= first; --fd)
        if (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 && errno != EBADF)
            return -errno;
    return 0;
#elif defined(__OpenBSD__)
    int left = getdtablecount(), limit = getdtablesize();
    for (int fd = 0; left > 0 && fd < limit; ++fd) {
        if (fcntl(fd, F_GETFD) < 0) {
            if (errno != EBADF)
                return -errno;
            continue;
        }
        --left;
        if (fd >= first && fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
            return -errno;
    }
    return left ? -EIO : 0;
#else
    return -ENOTSUP;
#endif
}

int n2t_plat_exec_verified_file(int fd, const struct n2t_exec_stage *stage,
                                bool allow_script, char *const argv[], char *const envp[])
{
    (void)stage;
#if defined(__FreeBSD__) || defined(__NetBSD__)
    /* FreeBSD can start the interpreter even if its /dev/fd script would close. */
    char magic[2];
    ssize_t n = pread(fd, magic, sizeof magic, 0);
    if (n < 0)
        return -1;
    if (n != sizeof magic || magic[0] != '#' || magic[1] != '!')
        return fexecve(fd, argv, envp);
    if (!allow_script) {
        errno = ENOEXEC;
        return -1;
    }
    int script = fcntl(fd, F_DUPFD, 3);
    if (script < 0)
        return -1;
    fexecve(script, argv, envp);
    int error = errno;
    close(script);
    errno = error;
#else
    (void)fd;
    (void)allow_script;
    (void)argv;
    (void)envp;
    errno = ENOTSUP;
#endif
    return -1;
}

int n2t_plat_self_executable(char *out, size_t cap)
{
    if (!out || !cap)
        return -EINVAL;
#if defined(__FreeBSD__) || defined(__NetBSD__)
#ifdef __FreeBSD__
    int mib[] = {CTL_KERN, KERN_PROC, KERN_PROC_PATHNAME, -1};
#else
    int mib[] = {CTL_KERN, KERN_PROC_ARGS, -1, KERN_PROC_PATHNAME};
#endif
    char path[PATH_MAX];
    size_t size = sizeof path;
    if (sysctl(mib, 4, path, &size, NULL, 0) < 0)
        return -errno;
    if (!size || !path[0] || path[size - 1])
        return -ENOENT;
    if (size > cap)
        return -ENAMETOOLONG;
    memcpy(out, path, size);
    return 0;
#else
    return -ENOTSUP;
#endif
}
#endif
