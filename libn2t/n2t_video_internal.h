#include "n2t_video.h"
#include <string.h>

#define VIDEO_BACKEND_OFFSET (4096u * 2160 * 4 + 64)
/* Encode input format reported by the helper. */
#define VIDEO_RGB_OFFSET (VIDEO_BACKEND_OFFSET - 1)
#define VIDEO_CAPACITY (VIDEO_BACKEND_OFFSET + 2)

#ifdef N2T_VIDEO_PROFILE
#define VIDEO_PROFILE_OFFSET (VIDEO_BACKEND_OFFSET - 64)
struct video_profile {
    uint64_t start, input, copied, decoded, downloaded, converted, end;
    uint32_t sequence;
} __attribute__((packed));
struct encode_profile {
    uint64_t sequence, start, prepared, received, validated, end, cpu;
};
_Static_assert(VIDEO_PROFILE_OFFSET + sizeof(struct video_profile) <= VIDEO_RGB_OFFSET,
               "decode profile overlaps RGB marker");
_Static_assert(VIDEO_PROFILE_OFFSET + sizeof(struct encode_profile) <= VIDEO_RGB_OFFSET,
               "encode profile overlaps RGB marker");
#endif

enum backend { UNKNOWN, NVIDIA, VA, SOFTWARE };
enum backend n2t_video_decoder(unsigned width, unsigned height);

/* The encode IDR byte carries the preferred backend on decode submission. */
#define VIDEO_HINT_OFFSET (VIDEO_BACKEND_OFFSET + 1)

static inline enum backend video_next(enum backend first, enum backend current)
{
    if (current == first) current = UNKNOWN;
    if (current + 1 == first) ++current;
    return current < SOFTWARE ? current + 1 : UNKNOWN;
}

enum backend n2t_video_backend(const n2t_video *v);
/* Decode reuses the backend byte for requests and the hint byte for replies.
 * Tags distinguish them from previous backend values and legacy hints. */
#define VIDEO_REQUEST 0x80
#define VIDEO_REPLY 0x40
#define VIDEO_FORMATS (N2T_VIDEO_NV12 | N2T_VIDEO_IYUV)
#define VIDEO_COLORSPACE_SHIFT 2
#define VIDEO_COLORSPACE_MASK (3u << VIDEO_COLORSPACE_SHIFT)
#define VIDEO_SOCKET 3
#define VIDEO_MEMORY 4

#include <sys/socket.h>

static inline ssize_t video_send(int fd, void *data, size_t size)
{
    struct iovec iov = {data, size};
    struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1};
    return sendmsg(fd, &msg, MSG_NOSIGNAL);
}

struct video_job {
    unsigned width, height, format, decode, bytes, predict;
};

static inline int video_valid(struct video_job j)
{
    return j.width && j.height && j.width <= 4096 && j.height <= 4096 && !((j.width | j.height) & 1) &&
           j.width * j.height <= 4096 * 2160 &&
           (j.format == N2T_PIXEL_FORMAT_RGBA8 || j.format == N2T_PIXEL_FORMAT_BGRA8) && j.bytes &&
           (j.decode ? j.bytes <= N2T_MAX_PAYLOAD_LEN : j.bytes == j.width * j.height * 4);
}

/* Even dimensions give a whole number of four-pixel groups. */
static inline int video_copy_pixels(uint8_t *restrict dst, const uint8_t *restrict src, size_t groups)
{
    uint32_t mask = UINT32_MAX;
    for (size_t i = 0; i < groups * 16; i += 4) {
        uint32_t pixel;
        memcpy(&pixel, src + i, sizeof pixel);
        mask &= pixel;
        memcpy(dst + i, &pixel, sizeof pixel);
    }
    return ((unsigned char *)&mask)[3] == 255;
}

/* Valid encode sizes only. A rejected disjoint copy leaves idle scratch dirty. */
static inline int video_copy_opaque(uint8_t *dst, const uint8_t *src, size_t bytes)
{
    uintptr_t a = (uintptr_t)dst, b = (uintptr_t)src;
    if ((a > b ? a - b : b - a) < bytes) {
        if (!n2t_video_opaque(src, bytes)) return 0;
        memmove(dst, src, bytes);
        return 1;
    }

    return video_copy_pixels(dst, src, bytes / 16);
}
