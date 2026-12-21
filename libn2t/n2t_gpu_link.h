#ifndef N2T_GPU_LINK_H
#define N2T_GPU_LINK_H

/* Private Linux SOCK_SEQPACKET between trusted local processes of the same ABI.
 * Each socket owns one slot. Closing it permanently retires the allocation. */
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static inline unsigned long long n2t_gpu_now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000ULL + t.tv_nsec;
}

typedef struct {
    uint64_t base_sequence, modifier;
    uint32_t sequence, x, y, width, height, format, stride, offset;
} n2t_gpu_frame;

static inline int n2t_gpu_send(int socket, const n2t_gpu_frame *frame, int fd)
{
    union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof fd)]; } control = {0};
    struct iovec iov = {(void *)frame, sizeof *frame};
    struct msghdr m = {.msg_iov = &iov, .msg_iovlen = 1,
                       .msg_control = control.bytes, .msg_controllen = sizeof control.bytes};
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof fd);
    memcpy(CMSG_DATA(c), &fd, sizeof fd);
    ssize_t n = sendmsg(socket, &m, MSG_DONTWAIT | MSG_NOSIGNAL);
    return n == sizeof *frame ? 0 : n < 0 ? -errno : -EIO;
}

/* Keep the last accepted packet in *frame, initially zero for each link. */
static inline int n2t_gpu_receive(int socket, n2t_gpu_frame *frame, int *fd)
{
    *fd = -1;
    n2t_gpu_frame packet, *f = &packet;
    union { struct cmsghdr align; char bytes[CMSG_SPACE(sizeof(int))]; } control;
    struct iovec iov = {f, sizeof *f};
    struct msghdr m = {.msg_iov = &iov, .msg_iovlen = 1,
                       .msg_control = control.bytes, .msg_controllen = sizeof control.bytes};
    ssize_t n = recvmsg(socket, &m, MSG_DONTWAIT | MSG_CMSG_CLOEXEC);
    if (n < 0) return errno == EAGAIN ? 0 : -errno;
    struct cmsghdr *c = CMSG_FIRSTHDR(&m);
    if (!c || c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
        return n ? -EPROTO : -EPIPE;
    int *fds = (int *)CMSG_DATA(c);
    size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
    if (count == 1 && n == sizeof *f && !(m.msg_flags & (MSG_TRUNC | MSG_CTRUNC)) &&
        f->sequence && f->sequence == frame->sequence + 1 && f->base_sequence &&
        (!frame->sequence || (f->base_sequence == frame->base_sequence &&
            f->x == frame->x && f->y == frame->y && f->width == frame->width && f->height == frame->height)) &&
        f->width && f->height && f->width <= 32767 &&
        f->height <= 32767 && f->width * f->height <= 4096 * 4096 &&
        f->offset <= INT32_MAX && f->stride && f->stride <= INT32_MAX) {
        off_t size = lseek(fds[0], 0, SEEK_END);
        uint64_t end = (uint64_t)f->offset + f->stride;
        if (!f->modifier)
            end = f->stride < f->width * 4 ? UINT64_MAX :
                  f->offset + (uint64_t)(f->height - 1) * f->stride + f->width * 4;
        if (size > 0 && end <= (uint64_t)size) {
            *frame = packet;
            *fd = fds[0];
            return 1;
        }
    }
    for (size_t i = 0; i < count; ++i) close(fds[i]);
    return -EPROTO;
}

static inline int n2t_gpu_release(int socket, uint32_t sequence)
{
    ssize_t n = send(socket, &sequence, sizeof sequence, MSG_DONTWAIT | MSG_NOSIGNAL);
    return n == sizeof sequence ? 0 : n < 0 ? -errno : -EIO;
}

static inline int n2t_gpu_released(int socket, uint32_t sequence)
{
    uint32_t ack;
    ssize_t n = recv(socket, &ack, sizeof ack, MSG_DONTWAIT | MSG_TRUNC);
    if (n < 0) return errno == EAGAIN ? 0 : -errno;
    return n == sizeof ack && ack == sequence ? 1 : n ? -EPROTO : -EPIPE;
}
#endif
