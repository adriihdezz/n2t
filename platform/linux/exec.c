#define _GNU_SOURCE
#define _LARGEFILE64_SOURCE 1
#include "n2t_platform.h"

#ifdef __linux__
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <unistd.h>
#if __has_include(<linux/close_range.h>)
#include <linux/close_range.h>
#endif

#ifdef SYS_getdents64
/* After fork, avoid allocating a DIR and include fds above a lowered RLIMIT_NOFILE. */
static int mark_proc_fds(int dir, int first)
{
    char buf[4096];
    const size_t names = offsetof(struct dirent64, d_name);
    for (;;) {
        long n = syscall(SYS_getdents64, dir, buf, sizeof buf);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0)
            return n ? -errno : 0;
        for (size_t off = 0; off < (size_t)n;) {
            unsigned short len;
            if ((size_t)n - off <= names)
                return -EIO;
            memcpy(&len, buf + off + offsetof(struct dirent64, d_reclen), sizeof len);
            if (len <= names || len > (size_t)n - off)
                return -EIO;
            const char *name = buf + off + names;
            off += len;
            if (!memchr(name, 0, len - names) || !*name)
                return -EIO;
            if (!strcmp(name, ".") || !strcmp(name, ".."))
                continue;
            int fd = 0;
            for (; *name; ++name) {
                int digit = *name - '0';
                if (digit < 0 || digit > 9 || fd > (INT_MAX - digit) / 10)
                    return -EIO;
                fd = fd * 10 + digit;
            }
            if (fd >= first && fd != dir && fcntl(fd, F_SETFD, FD_CLOEXEC) < 0)
                return -errno;
        }
    }
}
#endif

int n2t_plat_prepare_exec_fds(int first)
{
    if (first < 0)
        return -EINVAL;
#if defined(SYS_close_range) && defined(CLOSE_RANGE_CLOEXEC) && !defined(N2T_VIDEO_NO_CLOSE_RANGE)
    if (!syscall(SYS_close_range, (unsigned)first, UINT_MAX, CLOSE_RANGE_CLOEXEC))
        return 0;
    if (errno != ENOSYS && errno != EINVAL && errno != EPERM)
        return -errno;
#endif
#ifdef SYS_getdents64
    int dir = open("/proc/self/fd", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0)
        return -errno;
    int rc = mark_proc_fds(dir, first);
    close(dir);
    return rc;
#else
    return -ENOTSUP;
#endif
}

static int exec_fallback(int fd, char *const argv[], char *const envp[])
{
#ifdef __ANDROID__
    char path[32];
    snprintf(path, sizeof path, "/proc/self/fd/%d", fd);
    return execve(path, argv, envp);
#else
    return fexecve(fd, argv, envp);
#endif
}

int n2t_plat_exec_verified_file(int fd, const struct n2t_exec_stage *stage,
                                bool allow_script, char *const argv[], char *const envp[])
{
    (void)stage;
#if defined(SYS_execveat) && defined(AT_EMPTY_PATH)
    syscall(SYS_execveat, fd, "", argv, envp, AT_EMPTY_PATH);
#else
    errno = ENOSYS;
#endif
#ifdef __ANDROID__
    /* procfs exec may start the interpreter even when its script fd would close. */
    if (errno == ENOSYS && !allow_script)
        return exec_fallback(fd, argv, envp);
#else
    if (errno == ENOSYS)
        exec_fallback(fd, argv, envp);
#endif
    if (!allow_script || (errno != ENOENT && errno != ENOEXEC && errno != ENOSYS))
        return -1;
    /* A shebang interpreter needs the verified descriptor to reopen its script. */
    int script = fcntl(fd, F_DUPFD, 3);
    if (script < 0)
        return -1;
    exec_fallback(script, argv, envp);
    int error = errno;
    close(script);
    errno = error;
    return -1;
}

int n2t_plat_self_executable(char *out, size_t cap)
{
    if (!out || !cap)
        return -EINVAL;
    ssize_t n = readlink("/proc/self/exe", out, cap);
    if (n < 0)
        return -errno;
    if ((size_t)n == cap)
        return -ENAMETOOLONG;
    out[n] = 0;
    return 0;
}

int n2t_plat_bind_child_lifetime(int64_t parent)
{
    if (parent <= 0 || parent > INT_MAX)
        return -EINVAL;
    if (prctl(PR_SET_PDEATHSIG, SIGKILL, 0L, 0L, 0L) < 0)
        return -errno;
    return getppid() == parent ? 0 : -ESRCH;
}

int n2t_plat_adopt_descendants(void)
{
    return prctl(PR_SET_CHILD_SUBREAPER, 1L, 0L, 0L, 0L) < 0 ? -errno : 0;
}
#endif
