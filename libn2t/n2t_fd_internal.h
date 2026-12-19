#ifndef N2T_FD_INTERNAL_H
#define N2T_FD_INTERNAL_H

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/syscall.h>
#endif

#if defined(__linux__) && defined(MFD_CLOEXEC)
static inline int n2t_memfd_create(const char *name, unsigned int flags)
{
#if defined(__ANDROID__) && (!defined(__ANDROID_API__) || __ANDROID_API__ < 30)
#ifdef SYS_memfd_create
    return (int)syscall(SYS_memfd_create, name, flags);
#else
    (void)name;
    (void)flags;
    errno = ENOSYS;
    return -1;
#endif
#else
    return memfd_create(name, flags);
#endif
}
#endif

static inline int n2t_tmpfd(const char *name)
{
#if defined(__linux__) && defined(MFD_CLOEXEC)
    return n2t_memfd_create(name, MFD_CLOEXEC);
#else
    (void)name;
    FILE *file = tmpfile();
    if (!file)
        return -1;
    int fd = fcntl(fileno(file), F_DUPFD_CLOEXEC, 3);
    int saved = errno;
    fclose(file);
    errno = saved;
    return fd;
#endif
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
#if (defined(__linux__) && defined(_GNU_SOURCE)) || defined(__FreeBSD__)
    return pipe2(pair, O_CLOEXEC | (nonblock ? O_NONBLOCK : 0));
#else
    return pipe(pair) < 0 ? -1 : n2t_configure_pair(pair, nonblock);
#endif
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
#if ((defined(__linux__) && defined(_GNU_SOURCE)) || defined(__FreeBSD__)) && \
    defined(SOCK_CLOEXEC) && defined(SOCK_NONBLOCK)
    return accept4(listener, NULL, NULL, SOCK_CLOEXEC | (nonblock ? SOCK_NONBLOCK : 0));
#else
    return n2t_configure_socket(accept(listener, NULL, NULL), nonblock);
#endif
}

#endif
