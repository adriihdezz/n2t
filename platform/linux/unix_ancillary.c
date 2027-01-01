#define _GNU_SOURCE
#include "n2t_platform.h"

#ifdef __linux__
#include <errno.h>
#include <sys/socket.h>

int n2t_plat_prepare_unix_stream(int fd)
{
#ifdef SO_PASSPIDFD
    if (fd < 0) {
        errno = EBADF;
        return -1;
    }
    int off = 0;
    if (setsockopt(fd, SOL_SOCKET, SO_PASSPIDFD, &off, sizeof off) < 0 &&
        errno != ENOPROTOOPT && errno != EINVAL)
        return -1;
#else
    (void)fd;
#endif
    return 0;
}
#endif
