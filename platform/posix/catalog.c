#define _GNU_SOURCE
#include "n2t_platform.h"
#include "platform_internal.h"

#include <string.h>
#include <unistd.h>

const char *n2t_plat_catalog_traversal_root(const char *path)
{
#ifdef N2T_HAVE_TERMUX
    /* Termux can traverse /data but cannot open it for reading. */
    static const char files[] = "/data/data/com.termux/files";
    size_t n = sizeof files - 1;
    if (path && !strncmp(path, files, n) && (!path[n] || path[n] == '/'))
        return files;
#else
    (void)path;
#endif
    return "/";
}

unsigned n2t_plat_catalog_forbidden_mode(bool traversal_root, uint64_t uid, uint64_t gid)
{
#ifdef N2T_HAVE_TERMUX
    if (traversal_root && uid == geteuid() && gid == getegid())
        return 0002;
#else
    (void)traversal_root;
    (void)uid;
    (void)gid;
#endif
    return 0022;
}

#ifndef N2T_CATALOG_OPEN_MODE
#define N2T_CATALOG_OPEN_MODE (O_RDONLY | O_NONBLOCK)

int n2t_plat_catalog_entry_access(int dirfd, const char *name, bool executable, int *fd)
{
    if (!fd || !name)
        return -EINVAL;
    if (*fd < 0)
        return -EBADF;
    return executable && faccessat(dirfd, name, X_OK, 0) < 0 ? -errno : 0;
}
#endif

int n2t_plat_open_catalog_entry(int dirfd, const char *name)
{
    if (!name || !*name || strchr(name, '/') || !strcmp(name, ".") || !strcmp(name, "..")) {
        errno = EINVAL;
        return -1;
    }
    return openat(dirfd, name, O_NOFOLLOW | O_CLOEXEC | N2T_CATALOG_OPEN_MODE);
}
