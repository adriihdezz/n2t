#pragma once
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static void probe(int fd, const char *path) {
    char value[32];
    snprintf(value, sizeof value, "%d", fd);
    assert(!setenv("N2T_TEST_COUNTER", value, 1));
    assert(!setenv("LD_PRELOAD", path, 1));
}

static off_t captures(int fd) {
    off_t n = lseek(fd, 0, SEEK_CUR);
    assert(n >= 0);
    return n;
}

static int64_t milliseconds(void) {
    struct timespec ts;
    assert(!clock_gettime(CLOCK_MONOTONIC, &ts));
    return ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}
