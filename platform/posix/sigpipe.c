#define _POSIX_C_SOURCE 200809L
#include "n2t_platform.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static void drain_sigpipe(const sigset_t *mask)
{
#if defined(_POSIX_REALTIME_SIGNALS) && _POSIX_REALTIME_SIGNALS < 0
    /* Darwin and OpenBSD lack sigtimedwait. */
    sigset_t pending;
    int sig;
    if (!sigpending(&pending) && sigismember(&pending, SIGPIPE))
        sigwait(mask, &sig);
#else
    while (sigtimedwait(mask, NULL, &(struct timespec){0}) < 0 && errno == EINTR)
        continue;
#endif
}

/* Preserve the caller's pending SIGPIPE and process-wide signal disposition. */
static ssize_t guarded_write(int fd, const struct iovec *iov, int count,
                             const struct msghdr *msg)
{
    sigset_t mask, old, pending;
    sigemptyset(&mask);
    sigaddset(&mask, SIGPIPE);
    int rc = pthread_sigmask(SIG_BLOCK, &mask, &old);
    if (rc) {
        errno = rc;
        return -1;
    }
    int was_pending = sigpending(&pending) < 0 || sigismember(&pending, SIGPIPE);
    ssize_t n = msg ? sendmsg(fd, msg, 0) : writev(fd, iov, count);
    int saved = errno;
    if (n < 0 && saved == EPIPE && !was_pending)
        drain_sigpipe(&mask);
    pthread_sigmask(SIG_SETMASK, &old, NULL);
    errno = saved;
    return n;
}

ptrdiff_t n2t_plat_write_no_sigpipe(int fd, const void *iov, int count)
{
    return guarded_write(fd, iov, count, NULL);
}

ptrdiff_t n2t_plat_sendmsg_no_sigpipe(int fd, const void *msg)
{
    return guarded_write(fd, NULL, 0, msg);
}
