#define _GNU_SOURCE
#include "n2t_platform.h"
#include "platform_internal.h"

#include <sys/socket.h>
#include <unistd.h>

#ifndef N2T_HAVE_EXEC_STAGE
int n2t_plat_stage_verified_file(int fd, int dirfd, const char *name,
                                 struct n2t_exec_stage **out)
{
    (void)fd;
    (void)dirfd;
    (void)name;
    if (!out)
        return -EINVAL;
    *out = NULL;
    return 0;
}

void n2t_plat_release_exec_stage(struct n2t_exec_stage *stage)
{
    (void)stage;
}
#endif

#ifndef N2T_HAVE_LINUX_PROCESS
int n2t_plat_bind_child_lifetime(int64_t parent)
{
    (void)parent;
    return -ENOTSUP;
}

int n2t_plat_adopt_descendants(void)
{
    return -ENOTSUP;
}

int n2t_plat_disable_core_dumps(void)
{
    return -ENOTSUP;
}

int n2t_plat_process_cwd(int64_t pid, char *out, size_t cap)
{
    (void)pid;
    (void)out;
    (void)cap;
    return -ENOTSUP;
}

int n2t_plat_process_name(int64_t pid, char *out, size_t cap)
{
    (void)pid;
    (void)out;
    (void)cap;
    return -ENOTSUP;
}

int n2t_plat_child_session_cwd(int64_t parent_pid, char *dir, size_t cap)
{
    (void)parent_pid;
    (void)dir;
    (void)cap;
    return -ENOTSUP;
}
#endif

#ifndef N2T_HAVE_LANDLOCK
int n2t_plat_restrict_helper_access(int file, bool prompt)
{
    (void)file;
    (void)prompt;
    return 0;
}
#endif

#ifdef N2T_HAVE_GETPEEREID
int n2t_plat_peer_uid(int fd, uint64_t *uid)
{
    if (!uid)
        return -EINVAL;
    /* On macOS, getpeereid can succeed on an unconnected Unix socket. */
    struct sockaddr_storage addr = {0};
    socklen_t len = sizeof addr;
    if (getpeername(fd, (struct sockaddr *)&addr, &len) < 0)
        return -errno;
    if (addr.ss_family != AF_UNIX)
        return -EAFNOSUPPORT;

    uid_t peer;
    gid_t group;
    if (getpeereid(fd, &peer, &group) < 0)
        return -errno;
    *uid = peer;
    return 0;
}
#elif !defined(N2T_HAVE_LINUX_PROCESS)
int n2t_plat_peer_uid(int fd, uint64_t *uid)
{
    (void)fd;
    (void)uid;
    return -ENOTSUP;
}
#endif
