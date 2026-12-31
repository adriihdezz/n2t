#define _GNU_SOURCE
#include "n2t_platform.h"
#include "platform_internal.h"

#include <string.h>
#include <sys/param.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#ifndef N2T_HAVE_UNIX_STREAM_HOOKS
int n2t_plat_prepare_unix_stream(int fd)
{
    (void)fd;
    return 0;
}
#endif

static int check_stream(int fd)
{
    struct sockaddr_storage addr;
    socklen_t len = sizeof addr;
    if (getsockname(fd, (struct sockaddr *)&addr, &len) < 0)
        return -errno;
    int type;
    len = sizeof type;
    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) < 0)
        return -errno;
    return addr.ss_family == AF_UNIX && type == SOCK_STREAM ? 0 : -EPROTOTYPE;
}

static int collect_rights(struct msghdr *msg, int *out)
{
    /* Padding can fit another fd. Even on MSG_CTRUNC, every descriptor
     * in the visible prefix belongs to us. */
    unsigned char *control = msg->msg_control;
    int error = (msg->msg_flags & (MSG_CTRUNC | MSG_TRUNC)) ? -EMSGSIZE : 0;
    for (size_t pos = 0; pos + CMSG_LEN(0) <= msg->msg_controllen;) {
        struct cmsghdr *c = (struct cmsghdr *)(control + pos);
        size_t available = msg->msg_controllen - pos;
        size_t bytes = c->cmsg_len;
        if (bytes > available) {
            bytes = available;
            error = -EMSGSIZE;
        }
        if (bytes < CMSG_LEN(0)) {
            error = -EPROTO;
            break;
        }
        size_t payload = bytes - CMSG_LEN(0);
        pos += CMSG_SPACE(payload);
#ifdef N2T_HAVE_UNIX_STREAM_HOOKS
        if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_CREDENTIALS &&
            payload == sizeof(struct ucred))
            continue;
#endif
        if (!out)
            error = -EPROTO;
        if (c->cmsg_level != SOL_SOCKET)
            continue;
        bool rights = c->cmsg_type == SCM_RIGHTS;
#ifdef N2T_SCM_PIDFD
        if (!rights && c->cmsg_type != N2T_SCM_PIDFD)
#else
        if (!rights)
#endif
            continue;
        if (payload % sizeof(int))
            error = -EMSGSIZE;
        for (size_t off = 0; off + sizeof(int) <= payload; off += sizeof(int)) {
            int received;
            memcpy(&received, CMSG_DATA(c) + off, sizeof received);
            if (!rights || !out) {
                close(received);
            } else if (*out < 0) {
                *out = received;
            } else {
                close(received);
                error = -EMSGSIZE;
            }
        }
    }
    return error;
}

enum receive_mode { BYTES, MARKER, FRAGMENT };

static ptrdiff_t receive_unix(int fd, void *buf, size_t len, int *out, enum receive_mode mode)
{
    if (mode != BYTES) {
        if (!out || !buf || !len)
            return -EINVAL;
        int rc = check_stream(fd);
        if (rc)
            return rc;
    }

    _Alignas(struct cmsghdr) unsigned char control[N2T_UNIX_CONTROL_SIZE];
    struct iovec iov = { buf, len };
    struct msghdr msg = { .msg_iov = &iov, .msg_iovlen = 1,
        .msg_control = control, .msg_controllen = sizeof control };
#ifndef N2T_HAVE_UNIX_STREAM_HOOKS
    if (mode == BYTES) {
        msg.msg_control = NULL;
        msg.msg_controllen = 0;
    }
#endif
    int flags = mode == FRAGMENT ? MSG_DONTWAIT : 0;
#ifdef MSG_CMSG_CLOEXEC
    flags |= MSG_CMSG_CLOEXEC;
#endif
    ssize_t n;
    do {
        n = recvmsg(fd, &msg, flags);
    } while (n < 0 && errno == EINTR && mode == MARKER);
    if (n < 0)
        return errno == EWOULDBLOCK ? -EAGAIN : -errno;

    if (msg.msg_controllen > sizeof control) {
        msg.msg_controllen = sizeof control;
        msg.msg_flags |= MSG_CTRUNC;
    }
    int first = -1;
    int error = collect_rights(&msg, mode == BYTES ? NULL : &first);
    if (mode == BYTES)
        return error ? -EPROTO : n;
    if (first < 0) {
        if (error)
            return error;
        return mode == MARKER && n ? -EPROTO : n;
    }
#ifndef MSG_CMSG_CLOEXEC
    if (fcntl(first, F_SETFD, FD_CLOEXEC) < 0)
        error = -errno;
#endif
    if (error || !n || (mode == MARKER && *(unsigned char *)buf != 0)) {
        close(first);
        return error ? error : -EPROTO;
    }
    *out = first;
    return n;
}

ptrdiff_t n2t_plat_read_unix_bytes(int fd, void *buf, size_t len)
{
    return receive_unix(fd, buf, len, NULL, BYTES);
}

int n2t_plat_receive_unix_fd(int fd, int *out)
{
    unsigned char marker;
    return (int)receive_unix(fd, &marker, 1, out, MARKER);
}

ptrdiff_t n2t_plat_receive_unix_fragment(int fd, void *buf, size_t len, int *out)
{
    return receive_unix(fd, buf, len, out, FRAGMENT);
}
