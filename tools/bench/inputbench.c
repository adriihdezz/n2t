/* Ready input with real kernel write sizes and queued output.
 * Keep the archived SDK workload and its capped wrappers separately buildable. */
#define _GNU_SOURCE
#include "n2t_client.h"
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

static struct {
    int reads, writes, blocked, written, writes_before_read, bytes_before_read;
    int reads_at_first_write;
    bool split;
    int drain_fd, drain_size;
    char *padding;
} io;

ssize_t __real_writev(int, const struct iovec *, int);
ssize_t __wrap_writev(int fd, const struct iovec *v, int n)
{
    ssize_t rc = __real_writev(fd, v, n);
    io.writes++;
    if (rc < 0 && errno == EAGAIN) io.blocked++;
    if (rc > 0) {
        if (!io.written) io.reads_at_first_write = io.reads;
        io.written += (int)rc;
    }
    return rc;
}

ssize_t __real_readv(int, const struct iovec *, int);
ssize_t __wrap_readv(int fd, const struct iovec *v, int n)
{
    if (!io.reads) {
        io.writes_before_read = io.writes;
        io.bytes_before_read = io.written;
    }
    /* Short reads can be grouped before the first blocked write. */
    if (io.drain_size && io.blocked) {
        assert(read(io.drain_fd, io.padding, io.drain_size) == io.drain_size);
        io.drain_size = 0;
    }
    io.reads++;
    if (io.split) {
        assert(n > 0 && v[0].iov_len > 0);
        return __real_readv(fd, &(struct iovec){v[0].iov_base, 1}, 1);
    }
    return __real_readv(fd, v, n);
}

static int64_t ns(void)
{
    struct timespec t;
    assert(!clock_gettime(CLOCK_MONOTONIC, &t));
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

enum backing { SOCKET_PAIR, EMPTY_PIPE, FULL_PIPE, SPLIT_FULL_PIPE, SPLIT_DRAIN_PIPE };

static void trial(const char *name, enum backing backing)
{
    int in[2], out[2];
    if (backing == SOCKET_PAIR) {
        assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, in));
        out[0] = in[1];
        out[1] = in[0];
    } else {
        assert(!pipe(in) && !pipe(out));
    }
    n2t_client *client = n2t_client_from_transport(n2t_transport_stdio_open(in[0], out[1]));
    n2t_client *peer = n2t_client_from_transport(n2t_transport_stdio_open(out[0], in[1]));
    assert(client && peer);
    int prefilled = 0;
    char *padding = NULL;
    if (backing == FULL_PIPE || backing == SPLIT_FULL_PIPE || backing == SPLIT_DRAIN_PIPE) {
        int capacity = fcntl(out[1], F_GETPIPE_SZ);
        assert(capacity > 0);
        padding = calloc(1, capacity);
        assert(padding && write(out[1], padding, capacity) == capacity);
        assert(write(out[1], padding, 1) == -1 && errno == EAGAIN);
        prefilled = capacity;
    }

    char body[65536];
    memset(body, 'a', sizeof body - 1);
    body[sizeof body - 1] = 0;
    assert(!n2t_client_send_text(client, 1, body) && n2t_client_want_write(client));
    n2t_key_event key = {4, 0, N2T_KEY_ACTION_PRESS};
    uint8_t expected[64];
    int len = n2t_encode_key_event(expected, sizeof expected, &key);
    assert(len > 0 && !n2t_client_send_key(peer, 1, &key) && !n2t_client_flush(peer, 0));

    n2t_header h;
    const uint8_t *payload;
    size_t size;
    int fd;
    memset(&io, 0, sizeof io);
    io.split = backing == SPLIT_FULL_PIPE || backing == SPLIT_DRAIN_PIPE;
    if (backing == SPLIT_DRAIN_PIPE) {
        io.drain_fd = out[0];
        io.drain_size = prefilled;
        io.padding = padding;
    }
    int64_t start = ns();
    int rc = n2t_client_step(client, 10);
    int got = rc == 1 ? n2t_client_poll_frame(client, &h, &payload, &size, &fd) : 0;
    int64_t elapsed = ns() - start;
    io.split = false;
    io.drain_size = 0;
    free(padding);
    if (got == 1)
        assert(h.opcode == N2T_OP_KEY_EVENT && h.target_id == 1 && fd == -1 &&
               size == (size_t)len && !memcmp(payload, expected, size));
    const char *status = rc < 0 || got < 0 ? "error" : !rc ? "timeout" :
                         got ? "ok" : "no_delivery";
    printf("%s %s %lld %d %d %d %d %d %d %d %d %d\n", name, status, (long long)elapsed,
           io.reads, io.writes, io.blocked, io.written, n2t_client_want_write(client),
           io.writes_before_read, io.bytes_before_read, prefilled, io.reads_at_first_write);
    n2t_client_destroy(peer);
    n2t_client_destroy(client);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    for (int i = 0; i < atoi(argv[1]); ++i) {
        trial("key64", SOCKET_PAIR);
        trial("pipe64", EMPTY_PIPE);
        trial("full_pipe64", FULL_PIPE);
        trial("split_full_pipe64", SPLIT_FULL_PIPE);
        trial("split_drain_pipe64", SPLIT_DRAIN_PIPE);
    }
}
