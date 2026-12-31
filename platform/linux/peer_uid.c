#define _GNU_SOURCE
#include "n2t_platform.h"

#ifdef __linux__
#include <errno.h>
#include <sys/socket.h>
#include <sys/types.h>

static int peer_credentials(int fd, struct ucred *peer)
{
    struct sockaddr_storage addr;
    socklen_t addrlen = sizeof addr;
    if (getpeername(fd, (struct sockaddr *)&addr, &addrlen) < 0)
        return -errno;
    if (addrlen < sizeof addr.ss_family || addr.ss_family != AF_UNIX)
        return -EAFNOSUPPORT;

    socklen_t len = sizeof *peer;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, peer, &len) < 0)
        return -errno;
    return len == sizeof *peer && peer->uid != (uid_t)-1 ? 0 : -EPROTO;
}

int n2t_plat_peer_uid(int fd, uint64_t *uid)
{
    if (!uid)
        return -EINVAL;
    struct ucred peer;
    int rc = peer_credentials(fd, &peer);
    if (!rc)
        *uid = peer.uid;
    return rc;
}

int n2t_plat_peer_pid(int fd, int64_t *pid)
{
    if (!pid)
        return -EINVAL;
    struct ucred peer;
    int rc = peer_credentials(fd, &peer);
    if (rc)
        return rc == -ENOTSUP ? -EPROTO : rc;
    if (peer.pid <= 0)
        return -EPROTO;
    *pid = peer.pid;
    return 0;
}
#endif
