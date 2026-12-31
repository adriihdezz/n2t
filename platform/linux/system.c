#define _GNU_SOURCE
#include "n2t_platform.h"

#ifdef __linux__
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <linux/fs.h>

int n2t_plat_exchange_files(const char *a, const char *b)
{
#if defined(SYS_renameat2) && defined(RENAME_EXCHANGE)
    return syscall(SYS_renameat2, AT_FDCWD, a, AT_FDCWD, b, RENAME_EXCHANGE) < 0 ? -errno : 0;
#else
    (void)a;
    (void)b;
    return -ENOSYS;
#endif
}

int n2t_plat_catalog_entry_access(int dirfd, const char *name, bool executable, int *fd)
{
    (void)dirfd;
    (void)name;
    if (!fd)
        return -EINVAL;
    if (*fd < 0)
        return -EBADF;
    char path[32];
    snprintf(path, sizeof path, "/proc/self/fd/%d", *fd);
    if (executable) {
#ifdef __ANDROID__
        return access(path, X_OK) < 0 ? -errno : 0;
#else
        return faccessat(*fd, "", X_OK, AT_EMPTY_PATH | AT_EACCESS) < 0 ? -errno : 0;
#endif
    }

    /* Reopen the pinned inode even if its directory entry has changed. */
    int readable = open(path, O_RDONLY | O_CLOEXEC);
    if (readable < 0)
        return -errno;
    close(*fd);
    *fd = readable;
    return 0;
}
#endif
