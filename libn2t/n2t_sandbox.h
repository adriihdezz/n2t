#ifndef N2T_SANDBOX_H
#define N2T_SANDBOX_H

#include <stdbool.h>

#ifdef __linux__
#include <sys/syscall.h>
#if defined(__NR_landlock_create_ruleset) && __has_include(<linux/landlock.h>)
#define N2T_HAVE_LANDLOCK 1
#include <errno.h>
#include <linux/landlock.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef LANDLOCK_ACCESS_FS_REFER
#define LANDLOCK_ACCESS_FS_REFER (1ULL << 13)
#endif
#ifndef LANDLOCK_ACCESS_FS_TRUNCATE
#define LANDLOCK_ACCESS_FS_TRUNCATE (1ULL << 14)
#endif
#ifndef LANDLOCK_ACCESS_NET_BIND_TCP
#define LANDLOCK_ACCESS_NET_BIND_TCP (1ULL << 0)
#define LANDLOCK_ACCESS_NET_CONNECT_TCP (1ULL << 1)
#endif
#ifndef LANDLOCK_ACCESS_FS_IOCTL_DEV
#define LANDLOCK_ACCESS_FS_IOCTL_DEV (1ULL << 15)
#endif
#ifndef LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET
#define LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET (1ULL << 0)
#endif
#ifndef LANDLOCK_RESTRICT_SELF_TSYNC
#define LANDLOCK_RESTRICT_SELF_TSYNC (1U << 3)
#endif
#ifndef LANDLOCK_ACCESS_FS_RESOLVE_UNIX
#define LANDLOCK_ACCESS_FS_RESOLVE_UNIX (1ULL << 16)
#endif
#ifndef LANDLOCK_ACCESS_NET_BIND_UDP
#define LANDLOCK_ACCESS_NET_BIND_UDP (1ULL << 2)
#define LANDLOCK_ACCESS_NET_CONNECT_SEND_UDP (1ULL << 3)
#endif
#endif
#endif

static inline int n2t_sandbox_apply(int file, bool prompt)
{
#ifdef N2T_HAVE_LANDLOCK
    int abi = syscall(__NR_landlock_create_ruleset, NULL, 0, LANDLOCK_CREATE_RULESET_VERSION);
    if (abi < 0)
        return errno == ENOSYS || errno == EOPNOTSUPP ? 0 : -errno;

    if (file >= 0) {
        struct stat st;
        if (fstat(file, &st))
            return -errno;
        if (!S_ISREG(st.st_mode))
            return -EINVAL;
    }

    /* Stable UAPI prefix, including fields missing from older build headers. */
    struct {
        __u64 handled_access_fs, handled_access_net, scoped;
    } rules = {
        .handled_access_fs = LANDLOCK_ACCESS_FS_EXECUTE | LANDLOCK_ACCESS_FS_WRITE_FILE |
            LANDLOCK_ACCESS_FS_READ_FILE | LANDLOCK_ACCESS_FS_READ_DIR |
            LANDLOCK_ACCESS_FS_REMOVE_DIR | LANDLOCK_ACCESS_FS_REMOVE_FILE |
            LANDLOCK_ACCESS_FS_MAKE_CHAR | LANDLOCK_ACCESS_FS_MAKE_DIR |
            LANDLOCK_ACCESS_FS_MAKE_REG | LANDLOCK_ACCESS_FS_MAKE_SOCK |
            LANDLOCK_ACCESS_FS_MAKE_FIFO | LANDLOCK_ACCESS_FS_MAKE_BLOCK |
            LANDLOCK_ACCESS_FS_MAKE_SYM};
    if (prompt)
        rules.handled_access_fs &= ~LANDLOCK_ACCESS_FS_READ_FILE;
    if (abi >= 2)
        rules.handled_access_fs |= LANDLOCK_ACCESS_FS_REFER;
    if (abi >= 3)
        rules.handled_access_fs |= LANDLOCK_ACCESS_FS_TRUNCATE;
    if (abi >= 4)
        rules.handled_access_net = LANDLOCK_ACCESS_NET_BIND_TCP | LANDLOCK_ACCESS_NET_CONNECT_TCP;
    if (abi >= 5)
        rules.handled_access_fs |= LANDLOCK_ACCESS_FS_IOCTL_DEV;
    if (abi >= 6)
        rules.scoped = LANDLOCK_SCOPE_ABSTRACT_UNIX_SOCKET;
    if (abi >= 9)
        rules.handled_access_fs |= LANDLOCK_ACCESS_FS_RESOLVE_UNIX;
    if (abi >= 10)
        rules.handled_access_net |= LANDLOCK_ACCESS_NET_BIND_UDP | LANDLOCK_ACCESS_NET_CONNECT_SEND_UDP;

    int fd = syscall(__NR_landlock_create_ruleset, &rules, sizeof rules, 0);
    if (fd < 0)
        return -errno;
    struct landlock_path_beneath_attr read = {
        .allowed_access = LANDLOCK_ACCESS_FS_READ_FILE, .parent_fd = file};
    unsigned flags = abi >= 8 ? LANDLOCK_RESTRICT_SELF_TSYNC : 0;
    int rc = 0;
    if ((file >= 0 && syscall(__NR_landlock_add_rule, fd, LANDLOCK_RULE_PATH_BENEATH, &read, 0)) ||
        prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) ||
        syscall(__NR_landlock_restrict_self, fd, flags))
        rc = -errno;
    close(fd);
    return rc;
#else
    (void)file;
    (void)prompt;
    return 0;
#endif
}

/* Stack a final policy once the user has selected a readable file. */
static inline int n2t_sandbox_prompt(void)
{
    return n2t_sandbox_apply(-1, true);
}

static inline int n2t_sandbox_readonly_fd(int file)
{
    return n2t_sandbox_apply(file, false);
}

static inline int n2t_sandbox_no_fs(void)
{
    return n2t_sandbox_readonly_fd(-1);
}

#endif
