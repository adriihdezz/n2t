#ifndef N2T_FD_INTERNAL_H
#define N2T_FD_INTERNAL_H

#include "n2t_platform.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>

static inline int n2t_tmpfd(const char *name)
{
    return n2t_plat_open_temporary_buffer(name);
}

#ifdef MSG_NOSIGNAL
#define N2T_SEND_FLAGS MSG_NOSIGNAL
#else
#define N2T_SEND_FLAGS 0
#endif

static inline int n2t_no_sigpipe(int fd)
{
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
    int on = 1;
    return setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#else
    (void)fd;
    return 0;
#endif
}

static inline int n2t_configure_fd(int fd, int nonblock)
{
    int flags = fcntl(fd, F_GETFD);
    if (flags < 0 || (!(flags & FD_CLOEXEC) &&
                      fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0))
        return -1;
    if (!nonblock)
        return 0;
    flags = fcntl(fd, F_GETFL);
    if (flags < 0)
        return -1;
    return (flags & O_NONBLOCK) ? 0 : fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static inline int n2t_configure_pair(int pair[2], int nonblock)
{
    if (!n2t_configure_fd(pair[0], nonblock) && !n2t_configure_fd(pair[1], nonblock))
        return 0;
    int saved = errno;
    close(pair[0]);
    close(pair[1]);
    pair[0] = pair[1] = -1;
    errno = saved;
    return -1;
}

static inline int n2t_pipe(int pair[2], int nonblock)
{
    return n2t_plat_open_pipe(pair, nonblock);
}

static inline int n2t_socketpair(int type, int pair[2], int nonblock)
{
#if defined(SOCK_CLOEXEC) && defined(SOCK_NONBLOCK)
    return socketpair(AF_UNIX, type | SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0), 0, pair);
#else
    return socketpair(AF_UNIX, type, 0, pair) < 0 ? -1 : n2t_configure_pair(pair, nonblock);
#endif
}

static inline int n2t_configure_socket(int fd, int nonblock)
{
    if (fd >= 0 && n2t_configure_fd(fd, nonblock) < 0) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    return fd;
}

static inline int n2t_socket(int domain, int type, int nonblock)
{
#if defined(SOCK_CLOEXEC) && defined(SOCK_NONBLOCK)
    return socket(domain, type | SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0), 0);
#else
    return n2t_configure_socket(socket(domain, type, 0), nonblock);
#endif
}

static inline int n2t_accept(int listener, int nonblock)
{
    return n2t_plat_accept_connection(listener, nonblock);
}

#endif
