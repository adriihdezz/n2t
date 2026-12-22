#define _GNU_SOURCE
#include "n2t_video_internal.h"
#include <assert.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <poll.h>
#include <signal.h>
#include <time.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>

#ifdef N2T_VIDEO_NO_CLOSE_RANGE
static int deny_proc;
int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...)
{
    if (deny_proc && !strcmp(path, "/proc/self/fd")) {
        errno = EACCES;
        return -1;
    }
    return __real_open(path, flags);
}
#endif

static pthread_t caller;
pid_t __real_waitpid(pid_t, int *, int);
pid_t __wrap_waitpid(pid_t pid, int *status, int options)
{
    assert(pid > 0 && ((options & WNOHANG) || !pthread_equal(caller, pthread_self())));
    return __real_waitpid(pid, status, options);
}

static int finish(n2t_video *v, const void **out, size_t *len)
{
    struct pollfd fd = {n2t_video_fd(v), POLLIN, 0};
    for (int i = 0; i < 80; i++) {
        int rc = n2t_video_finish(v, out, len);
        if (rc) return rc;
        assert(poll(&fd, 1, 50) >= 0);
    }
    abort();
}

static void rejected(n2t_video *v)
{
    assert(!n2t_video_available());
    assert(!n2t_video_start());
    assert(n2t_video_reset(v) < 0 && n2t_video_fd(v) == -1);
    assert(!strcmp(n2t_video_backend_name(v), "unknown"));
}

static void check_copy(void)
{
    unsigned char buf[128] = {0}, expected[128];
    for (int offset = -1; offset <= 1; ++offset) {
        unsigned char *src = buf + 1, *dst = src + offset;
        for (int i = 0; i < 48; ++i) src[i] = i % 4 == 3 ? 255 : i;
        src[47] = 254;
        memcpy(expected, buf, sizeof buf);
        assert(!video_copy_opaque(dst, src, 48));
        assert(!memcmp(buf, expected, sizeof buf));
        src[47] = 255;
        memcpy(expected, src, 48);
        assert(video_copy_opaque(dst, src, 48) && !memcmp(dst, expected, 48));
    }
    unsigned char *src = buf + 1, *dst = buf + 65;
    for (int i = 0; i < 48; ++i) src[i] = i % 4 == 3 ? 255 : i;
    assert(video_copy_opaque(dst, src, 48) && !memcmp(dst, src, 48));
    src[23] = 254;
    assert(!video_copy_opaque(dst, src, 48));
    for (size_t size = 16; size <= 64; size += 16) {
        for (size_t i = 0; i < size; ++i) buf[i] = i % 4 == 3 ? 255 : i;
        assert(video_copy_opaque(buf + 64, buf, size));
        assert(!memcmp(buf, buf + 64, size));
    }
}

int main(int argc, char **argv)
{
    const char *base = strrchr(argv[0], '/');
    if (base && !strcmp(base, "/n2t-video")) {
        if (getenv("N2T_VIDEO_DECODER") || getenv("VIDEO_TEST_SENTINEL") ||
            fcntl(48, F_GETFD) >= 0 || fcntl(5, F_GETFD) >= 0) return 2;
        if (access("hang", F_OK)) raise(SIGSEGV);
        unsigned job[6];
        struct pollfd fd = {3, POLLIN, 0};
        if (poll(&fd, 1, 1000) != 1 || read(3, job, sizeof(job)) != sizeof(job)) return 3;
        if (job[0] == 64) {
            /* Legacy RGBA leaves the hint intact. Heights 66 through 72 exercise malformed replies. */
            unsigned size = job[0] * job[1] * 4;
            if (job[1] != 64) {
                unsigned char request;
                if (pread(4, &request, 1, VIDEO_BACKEND_OFFSET) != 1 ||
                    request != (VIDEO_REQUEST | N2T_VIDEO_IYUV)) return 4;
                /* Fixed bytes check the private ABI independently of the client's masks. */
                static const unsigned char replies[] = {
                    0x41, 0x42, 0x43, 0x52, /* unrequested, wrong size, both formats, unknown bit */
                    0x42, 0x46, 0x4a, 0x4e, /* IYUV in colorspace order */
                };
                unsigned index = (job[1] - 66) / 2;
                if (index >= sizeof replies) return 4;
                unsigned char tag = replies[index];
                if (pwrite(4, &tag, 1, VIDEO_HINT_OFFSET) != 1) return 4;
                if (job[1] != 68) size = size / 8 * 3;
            }
            return video_send(3, &size, sizeof size) == sizeof size ? 0 : 5;
        }
        for (;;)
            pause();
    }

    check_copy();
    assert(!unsetenv("N2T_VIDEO_DECODER"));
    assert(n2t_video_decoder(1920, 1080) == NVIDIA);
    assert(!setenv("N2T_VIDEO_DECODER", "vaapi ", 1));
    assert(n2t_video_decoder(1920, 1080) == NVIDIA);
    assert(!setenv("N2T_VIDEO_DECODER", "vaapi", 1));
    assert(n2t_video_decoder(1920, 1080) == VA && n2t_video_decoder(1920, 720) == NVIDIA);
    assert(!setenv("N2T_VIDEO_DECODER", "software", 1));
    assert(n2t_video_decoder(1920, 1080) == SOFTWARE && n2t_video_decoder(1280, 1080) == NVIDIA);
    assert(video_next(SOFTWARE, SOFTWARE) == NVIDIA && video_next(SOFTWARE, NVIDIA) == VA &&
           video_next(SOFTWARE, VA) == UNKNOWN);
    assert(video_next(VA, VA) == NVIDIA && video_next(VA, NVIDIA) == SOFTWARE &&
           video_next(VA, SOFTWARE) == UNKNOWN);
    assert(video_next(NVIDIA, NVIDIA) == VA && video_next(NVIDIA, VA) == SOFTWARE &&
           video_next(NVIDIA, SOFTWARE) == UNKNOWN);

    const unsigned rgba = N2T_PIXEL_FORMAT_RGBA8, bgra = N2T_PIXEL_FORMAT_BGRA8;
    unsigned char pixels[128 * 96 * 4] = {0};
    const void *out;
    size_t len;
    caller = pthread_self();
    struct sigaction old, ignore = {.sa_handler = SIG_IGN};
    assert(!sigaction(SIGCHLD, &ignore, &old));
    assert(!n2t_video_start());
    assert(!sigaction(SIGCHLD, &old, NULL));
    n2t_video *v = n2t_video_start();
    assert(v);
    assert(n2t_video_encode(v, 128, 96, rgba, pixels, sizeof pixels) < 0);
    assert(n2t_video_decode(v, 128, 96, rgba, pixels, N2T_MAX_PAYLOAD_LEN + 1) < 0);
    assert(n2t_video_decode_upload(v, 127, 96, VIDEO_FORMATS, "x", 1, 0) < 0);
    assert(n2t_video_decode_upload(v, 128, 95, VIDEO_FORMATS, "x", 1, 0) < 0);
    assert(n2t_video_decode_upload(v, 128, 96, 4, "x", 1, 0) < 0);
    for (int i = 0; i < 4; i++) {
        for (size_t k = 0; k < sizeof pixels; k += 4) {
            pixels[k] = i % 2 ? 0 : 255;
            pixels[k + 1] = 0;
            pixels[k + 2] = i % 2 ? 255 : 0;
            pixels[k + 3] = 255;
        }
        assert(!n2t_video_encode(v, 128, 96, i >= 2 ? bgra : rgba, pixels, sizeof pixels));
        if (!i) memset(pixels, 255, sizeof pixels); /* Busy retry must preserve the red snapshot. */
        assert(n2t_video_encode(v, 128, 96, rgba, pixels, sizeof pixels) < 0);
        assert(finish(v, &out, &len) == 1);
        if (i == 3) {
            n2t_video *fresh = n2t_video_start();
            const void *decoded;
            size_t bytes;
            assert(fresh && !n2t_video_decode(fresh, 128, 96, bgra, out, len));
            assert(finish(fresh, &decoded, &bytes) == 1 && bytes == sizeof pixels);
            assert(((const unsigned char *)decoded)[2] > 230);
            assert(!n2t_video_decode_upload(fresh, 128, 96, VIDEO_FORMATS, out, len, 0));
            assert(finish(fresh, &decoded, &bytes) == 1 && bytes == 128 * 96 * 3 / 2);
            unsigned fmt = n2t_video_upload_format(fresh);
            assert(fmt == N2T_VIDEO_NV12 || fmt == N2T_VIDEO_IYUV);
            assert(n2t_video_upload_colorspace(fresh) <= N2T_VIDEO_BT709_FULL);
            const unsigned char *y = decoded, *uv = y + 128 * 96;
            assert(y[0] > 70 && y[128 * 96 - 1] < 95 && uv[0] < 110);
            assert(uv[fmt == N2T_VIDEO_NV12 ? 1 : 64 * 48] > 220);
            assert(!n2t_video_decode_upload(fresh, 128, 96, VIDEO_FORMATS ^ fmt, out, len, 0));
            assert(finish(fresh, &decoded, &bytes) == 1 && bytes == sizeof pixels);
            assert(!n2t_video_upload_format(fresh) && n2t_video_upload_colorspace(fresh) == N2T_VIDEO_BT601_LIMITED);
            n2t_video_stop(fresh);
        }
        assert(!n2t_video_decode(v, 128, 96, rgba, out, len));
        assert(finish(v, &out, &len) == 1 && len == sizeof pixels);
        const unsigned char *p = out;
        int blue = (i % 2) ^ (i >= 2);
        assert(p[blue ? 2 : 0] > 230 && p[blue ? 0 : 2] < 20 && p[3] == 255);
    }
    assert(!n2t_video_decode(v, 128, 96, rgba, "bad", 3));
    assert(finish(v, &out, &len) == -1);
    int demand = argc == 2 && !strcmp(argv[1], "on-demand");
    int gop = demand || (argc == 2 && !strcmp(argv[1], "control"));
    n2t_video *normal = NULL;
    if (demand) {
        /* Keep a normal decoder running across the private test directory's helper swap. */
        normal = n2t_video_start();
        assert(normal && !rename("experimental", "n2t-video") && !n2t_video_reset(v));
    }
    for (unsigned i = 0; i <= (gop ? 304u : 61u); ++i) {
        if (i == 1) {
            assert(n2t_video_encode(v, 128, 96, rgba, pixels, sizeof pixels - 1) < 0);
            assert(n2t_video_encode(v, 128, 96, rgba, pixels, sizeof pixels + 1) < 0);
            pixels[sizeof pixels - 1] = 254;
            assert(n2t_video_encode_frame(v, 128, 96, rgba, pixels, sizeof pixels, 1) < 0);
            pixels[sizeof pixels - 1] = 255;
        }
        if (gop) {
            for (size_t k = 0; k < sizeof pixels; k += 4)
                pixels[k] = pixels[k + 1] = pixels[k + 2] = i % 2 ? 255 : 0;
            if (i == 303) assert(!n2t_video_reset(v));
        } else pixels[0] = i;
        assert(!n2t_video_encode_frame(v, 128, 96, rgba, pixels, sizeof pixels, i != 0 && i != 301));
        assert(finish(v, &out, &len) == 1);
        int idr = n2t_video_is_idr(v);
        assert(idr == (i == 0 || (!demand && i % 60 == 0) || i == 301 || i == 303));
        if (gop) assert(fwrite(out, 1, len, stdout) == len);
        if (normal && (i <= 60 || i >= 301)) {
            const void *decoded;
            size_t bytes;
            assert(!n2t_video_decode_frame(normal, 128, 96, rgba, out, len, !idr));
            assert(finish(normal, &decoded, &bytes) == (i == 60 ? -1 : 1));
        }
        if (i == 1) {
            n2t_video *fresh = n2t_video_start();
            const void *missing;
            size_t bytes;
            assert(fresh && !n2t_video_decode_frame(fresh, 128, 96, rgba, out, len, 1));
            assert(finish(fresh, &missing, &bytes) == -1);
            n2t_video_stop(fresh);
        }
        assert(!n2t_video_decode_frame(v, 128, 96, rgba, out, len, !idr));
        assert(finish(v, &out, &len) == 1 && len == sizeof pixels);
        if (gop) {
            unsigned gray = *(const unsigned char *)out;
            assert(i % 2 ? gray > 230 : gray < 20);
        }
    }
    if (normal) n2t_video_stop(normal);
    if (argc == 2 && !strcmp(argv[1], "failures")) {
        assert(!chmod(".", 0777));
        rejected(v);
        assert(!chmod(".", 0700));
        assert(!chmod("n2t-video", 0775));
        rejected(v);
        assert(!chmod("n2t-video", 0600));
        rejected(v);
        assert(!unlink("n2t-video"));
        rejected(v);
        assert(!symlink("check", "n2t-video"));
        rejected(v);
        assert(!unlink("n2t-video"));

        /* A trusted executable with an invalid image fails asynchronously. */
        assert(!close(creat("n2t-video", 0700)));
        assert(n2t_video_available() && !n2t_video_reset(v));
        assert(n2t_video_decode(v, 128, 96, rgba, "bad", 3) < 0 || finish(v, &out, &len) == -1);
        assert(n2t_video_fd(v) == -1);
        assert(!unlink("n2t-video") && !link("check", "n2t-video"));

        assert(!close(creat("hang", 0600)));
        struct rlimit limit;
        assert(!getrlimit(RLIMIT_NOFILE, &limit));
        struct rlimit lowered = {48, limit.rlim_max};
#ifdef N2T_VIDEO_NO_CLOSE_RANGE
        int high = fcntl(0, F_DUPFD, 49);
        assert(high >= 49 && !setrlimit(RLIMIT_NOFILE, &lowered));
        /* The mock would reply successfully if the child ran with the leaked fd. */
        deny_proc = 1;
        assert(!n2t_video_reset(v));
        assert(n2t_video_decode(v, 64, 64, rgba, "x", 1) < 0 || finish(v, &out, &len) == -1);
        deny_proc = 0;
        assert(!setrlimit(RLIMIT_NOFILE, &limit));
        close(high);
#endif
        assert(dup2(0, 48) == 48 && !setenv("VIDEO_TEST_SENTINEL", "1", 1));
        assert(!setrlimit(RLIMIT_NOFILE, &lowered));
        for (unsigned h = 64; h <= 80; h += 2) {
            assert(!n2t_video_reset(v));
            assert(!n2t_video_decode_upload(v, 64, h, N2T_VIDEO_IYUV, "x", 1, 0));
            if (h == 64) {
                assert(finish(v, &out, &len) == 1 && len == 64 * 64 * 4);
                assert(!n2t_video_upload_format(v));
            } else if (h >= 74) {
                assert(finish(v, &out, &len) == 1 && len == 64 * h * 3 / 2);
                assert(n2t_video_upload_format(v) == N2T_VIDEO_IYUV);
                assert(n2t_video_upload_colorspace(v) == (h - 74) / 2);
            } else assert(finish(v, &out, &len) == -1 && n2t_video_fd(v) == -1);
        }
        /* Leave a valid reply queued while the other helper times out. */
        n2t_video *queued = n2t_video_start();
        assert(queued && !n2t_video_decode(queued, 64, 64, rgba, "x", 1));
        struct pollfd ready = {n2t_video_fd(queued), POLLIN, 0};
        assert(poll(&ready, 1, 2000) == 1 && (ready.revents & POLLIN));
        assert(!n2t_video_reset(v));
        assert(!n2t_video_decode(v, 128, 96, rgba, "bad", 3));
        struct timespec start, end;
        clock_gettime(CLOCK_MONOTONIC, &start);
        assert(!n2t_video_finish(v, &out, &len));
        assert(finish(v, &out, &len) == -1 && n2t_video_fd(v) == -1);
        clock_gettime(CLOCK_MONOTONIC, &end);
        assert(end.tv_sec - start.tv_sec + (end.tv_nsec - start.tv_nsec) / 1e9 >= 2.9);
        assert(n2t_video_finish(queued, &out, &len) == -1 && n2t_video_fd(queued) == -1);
        assert(n2t_video_backend(queued) == UNKNOWN);
        n2t_video_stop(queued);
        close(48);
        assert(!setrlimit(RLIMIT_NOFILE, &limit));
    }
    n2t_video_stop(v);
    /* Observe without collecting a zombie on behalf of the library. */
    siginfo_t info;
    for (int i = 0; i < 1000; ++i) {
        if (waitid(P_ALL, 0, &info, WEXITED | WNOHANG | WNOWAIT) < 0 && errno == ECHILD)
            return 0;
        usleep(1000);
    }
    abort();
}
