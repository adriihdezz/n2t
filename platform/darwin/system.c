#include "n2t_platform.h"
#include "platform_internal.h"

#ifdef __APPLE__
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <sys/un.h>

const char *n2t_socket_fallback_dir(char *prefix_tmp)
{
    (void)prefix_tmp;
    return getenv("TMPDIR");
}

int n2t_plat_peer_pid(int fd, int64_t *pid)
{
    if (!pid)
        return -EINVAL;
    pid_t peer;
    socklen_t len = sizeof peer;
    if (getsockopt(fd, SOL_LOCAL, LOCAL_PEERPID, &peer, &len) < 0)
        return errno == ENOTSUP ? -EPROTO : -errno;
    if (len != sizeof peer || peer <= 0)
        return -EPROTO;
    *pid = peer;
    return 0;
}

int n2t_plat_exchange_files(const char *a, const char *b)
{
#ifdef RENAME_SWAP
    return renamex_np(a, b, RENAME_SWAP) < 0 ? -errno : 0;
#else
    (void)a;
    (void)b;
    return -ENOSYS;
#endif
}
#endif
