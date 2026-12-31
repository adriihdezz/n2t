#include "n2t_platform.h"

#if defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>

int n2t_plat_peer_pid(int fd, int64_t *pid)
{
#ifdef __OpenBSD__
    if (!pid)
        return -EINVAL;
    struct sockpeercred peer;
    socklen_t len = sizeof peer;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &peer, &len) < 0)
        return errno == ENOTSUP ? -EPROTO : -errno;
    if (len != sizeof peer || peer.pid <= 0)
        return -EPROTO;
    *pid = peer.pid;
    return 0;
#else
    (void)fd;
    (void)pid;
    return -ENOTSUP;
#endif
}

int n2t_plat_exchange_files(const char *a, const char *b)
{
    (void)a;
    (void)b;
    return -ENOSYS;
}
#endif
