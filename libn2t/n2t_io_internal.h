#ifndef N2T_IO_INTERNAL_H
#define N2T_IO_INTERNAL_H

#include "n2t_transport.h"
#include <time.h>

static inline int64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static inline int64_t deadline(int ms) { return ms < 0 ? -1 : now_ms() + ms; }

static inline int remaining(int64_t end)
{
    if (end < 0) return -1;
    int64_t left = end - now_ms();
    return left > 0 ? (int)left : 0;
}

/* Synchronous SDK setup. No descriptor escapes until connect succeeds. */
n2t_transport *n2t_transport_tcp_dial(const char *host, uint16_t port, int timeout_ms);

#endif
