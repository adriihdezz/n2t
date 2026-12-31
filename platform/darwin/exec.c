#include "n2t_platform.h"

#ifdef __APPLE__
#include <errno.h>
#include <fcntl.h>
#include <libproc.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/acl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

int n2t_plat_prepare_exec_fds(int first)
{
    if (first < 0)
        return -EINVAL;
    int size = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, NULL, 0);
    if (size <= 0)
        return errno ? -errno : -EIO;
    struct proc_fdinfo *fds = mmap(NULL, size, PROT_READ | PROT_WRITE,
                                   MAP_PRIVATE | MAP_ANON, -1, 0);
    if (fds == MAP_FAILED)
        return -errno;
    errno = 0;
    int n = proc_pidinfo(getpid(), PROC_PIDLISTFDS, 0, fds, size);
    int rc = 0;
    if (n <= 0 && errno)
        rc = -errno;
    else if (n < 0 || n >= size || n % sizeof *fds)
        rc = -EIO;
    else {
        for (size_t i = 0; i < (size_t)n / sizeof *fds; ++i) {
            int fd = fds[i].proc_fd;
            if (fd >= first && fcntl(fd, F_SETFD, FD_CLOEXEC) < 0) {
                rc = -errno;
                break;
            }
        }
    }
    munmap(fds, size);
    return rc;
}

struct n2t_exec_stage {
    int dir;
    char *alias;
    char path[PATH_MAX];
};

static int protected_acl(int fd)
{
    errno = 0;
    acl_t acl = acl_get_fd(fd);
    if (!acl)
        return errno == ENOENT ? 0 : -(errno ? errno : EIO);
    /* Reject mutating grants regardless of principal or inheritance flags. */
    const acl_permset_mask_t unsafe = ACL_WRITE_DATA | ACL_APPEND_DATA | ACL_DELETE |
        ACL_DELETE_CHILD | ACL_WRITE_ATTRIBUTES | ACL_WRITE_EXTATTRIBUTES |
        ACL_WRITE_SECURITY | ACL_CHANGE_OWNER;
    int rc = 0;
    acl_entry_t entry;
    for (int id = ACL_FIRST_ENTRY; ; id = ACL_NEXT_ENTRY) {
        if (acl_get_entry(acl, id, &entry) < 0) {
            /* Darwin signals the end of the ACL with EINVAL. */
            if (errno != EINVAL)
                rc = -errno;
            break;
        }
        acl_tag_t tag;
        acl_permset_mask_t mask;
        if (acl_get_tag_type(entry, &tag) < 0 || acl_get_permset_mask_np(entry, &mask) < 0) {
            rc = -errno;
            break;
        }
        if (tag != ACL_EXTENDED_DENY && (mask & unsafe)) {
            rc = -EPERM;
            break;
        }
    }
    acl_free(acl);
    return rc;
}

static bool same_file(const struct stat *a, const struct stat *b)
{
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino;
}

/* execve and interpreters resolve the whole path again, even after verification. */
static int protected_directory(int dirfd, struct n2t_exec_stage *stage, uid_t owner)
{
    struct stat expected, st;
    if (fstat(dirfd, &expected) < 0 || fcntl(dirfd, F_GETPATH, stage->path) < 0)
        return -errno;
    if (expected.st_uid != owner || stage->path[0] != '/')
        return -EPERM;
    int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
    stage->dir = open("/", flags);
    if (stage->dir < 0)
        return -errno;
    char *part = stage->path + 1;
    for (;;) {
        if (fstat(stage->dir, &st) < 0)
            return -errno;
        if ((st.st_uid != 0 && st.st_uid != owner) || (st.st_mode & 0022))
            return -EPERM;
        int rc = protected_acl(stage->dir);
        if (rc)
            return rc;
        if (!*part)
            break;
        char *end = part + strcspn(part, "/");
        char sep = *end;
        *end = 0;
        if (!strcmp(part, ".") || !strcmp(part, ".."))
            return -EPERM;
        int next = openat(stage->dir, part, flags);
        *end = sep;
        if (next < 0)
            return -errno;
        close(stage->dir);
        stage->dir = next;
        part = end + (sep != 0);
    }
    return same_file(&st, &expected) ? 0 : -ESTALE;
}

static bool safe_program(const struct stat *st)
{
    return S_ISREG(st->st_mode) && (st->st_uid == 0 || st->st_uid == geteuid()) &&
           !(st->st_mode & (0022 | S_ISUID | S_ISGID));
}

static int check_alias(const struct n2t_exec_stage *stage, const struct stat *verified)
{
    int fd = openat(stage->dir, stage->alias, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0)
        return -errno;
    struct stat st;
    int rc;
    if (fstat(fd, &st) < 0)
        rc = -errno;
    else if (!same_file(&st, verified) || st.st_uid != verified->st_uid || !safe_program(&st))
        rc = -EPERM;
    else if (faccessat(stage->dir, stage->alias, X_OK, 0) < 0)
        rc = -errno;
    else
        rc = protected_acl(fd);
    close(fd);
    return rc;
}

void n2t_plat_release_exec_stage(struct n2t_exec_stage *stage)
{
    if (!stage)
        return;
    if (stage->alias)
        unlinkat(stage->dir, stage->alias, 0);
    if (stage->dir >= 0)
        close(stage->dir);
    free(stage);
}

int n2t_plat_stage_verified_file(int fd, int dirfd, const char *name,
                                 struct n2t_exec_stage **out)
{
    if (!out || !name || !*name || strchr(name, '/') || !strcmp(name, ".") || !strcmp(name, ".."))
        return -EINVAL;
    struct stat verified;
    if (fstat(fd, &verified) < 0)
        return -errno;
    if (!safe_program(&verified))
        return -EPERM;
    struct n2t_exec_stage *stage = calloc(1, sizeof *stage);
    if (!stage)
        return -ENOMEM;
    stage->dir = -1;
    int rc = protected_directory(dirfd, stage, verified.st_uid);
    if (rc)
        goto fail;
    /* A sibling hard link retains both the verified inode and @loader_path. */
    size_t len = strlen(stage->path);
    char *alias = stage->path + len;
    int n = snprintf(alias, sizeof stage->path - len, "/.n2t-exec-%08x%08x%08x%08x",
                     arc4random(), arc4random(), arc4random(), arc4random());
    if (n < 0 || (size_t)n >= sizeof stage->path - len) {
        rc = -ENAMETOOLONG;
        goto fail;
    }
    if (linkat(stage->dir, name, stage->dir, alias + 1, 0) < 0) {
        rc = -errno;
        goto fail;
    }
    stage->alias = alias + 1;
    rc = check_alias(stage, &verified);
    if (rc)
        goto fail;
    *out = stage;
    return 0;
fail:
    n2t_plat_release_exec_stage(stage);
    return rc;
}

int n2t_plat_exec_verified_file(int fd, const struct n2t_exec_stage *stage,
                                bool allow_script, char *const argv[], char *const envp[])
{
    if (!stage) {
        errno = EINVAL;
        return -1;
    }
    struct stat verified, alias;
    if (fstat(fd, &verified) < 0 || lstat(stage->path, &alias) < 0)
        return -1;
    if (!same_file(&verified, &alias) || !safe_program(&alias)) {
        errno = EPERM;
        return -1;
    }
    if (!allow_script) {
        char magic[2];
        ssize_t n = pread(fd, magic, sizeof magic, 0);
        if (n < 0)
            return -1;
        if (n != sizeof magic || (magic[0] == '#' && magic[1] == '!')) {
            errno = ENOEXEC;
            return -1;
        }
    }
    return execve(stage->path, argv, envp);
}

int n2t_plat_self_executable(char *out, size_t cap)
{
    if (!out || !cap)
        return -EINVAL;
    uint32_t size = cap > UINT32_MAX ? UINT32_MAX : (uint32_t)cap;
    return _NSGetExecutablePath(out, &size) ? -ENAMETOOLONG : 0;
}
#endif
