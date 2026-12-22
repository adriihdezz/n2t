#define main video_main
#include "../video/main.c"
#undef main
#include <assert.h>

static void packed_recovery(void)
{
    assert(packed_format(N2T_PIXEL_FORMAT_RGBA8) == AV_PIX_FMT_RGBA);
    assert(packed_format(N2T_PIXEL_FORMAT_BGRA8) == AV_PIX_FMT_BGRA);
    assert(packed_format(0) == AV_PIX_FMT_NONE);

    struct session s = {.backend = NVIDIA, .packed = 1, .frames = 6};
    /* A failed predictive input must restart with an independent packet. */
    struct video_job j = {128, 96, N2T_PIXEL_FORMAT_RGBA8, 0, 128 * 96 * 4, 1};
    uint8_t *map = calloc(1, VIDEO_CAPACITY);
    AVFrame *cpu = av_frame_alloc();
    AVPacket *pkt = av_packet_alloc();
    /* An unopened codec rejects send without requiring a GPU. */
    s.ctx = avcodec_alloc_context3(NULL);
    assert(map && cpu && pkt && s.ctx);
    memset(map, 255, j.bytes);
    assert(!process(&s, j, map, cpu, NULL, pkt));
    assert(cpu->format == AV_PIX_FMT_RGBA && cpu->linesize[0] == 512 && cpu->data[0] == map);
    assert(cpu->buf[0] && !av_buffer_is_writable(cpu->buf[0]) && !s.scale);
    av_frame_unref(cpu);
    assert(map[0] == 255);
    assert(retry(&s, NVIDIA) && !s.packed && s.backend == NVIDIA && !s.frames);
    assert(retry(&s, NVIDIA) && s.backend == VA);
    assert(retry(&s, NVIDIA) && s.backend == SOFTWARE);

    assert(init(&s, j));
    unsigned size = process(&s, j, map, cpu, NULL, pkt);
    assert(size && access_unit(map, size, 1) && map[VIDEO_HINT_OFFSET] && !map[VIDEO_RGB_OFFSET]);
    assert(!retry(&s, NVIDIA));
    av_packet_free(&pkt);
    av_frame_free(&cpu);
    free(map);
}

int main(void)
{
    av_log_set_level(AV_LOG_QUIET);
    packed_recovery();
    struct SwsContext *scale = sws_getContext(32, 16, AV_PIX_FMT_YUV420P, 32, 16, AV_PIX_FMT_RGBA,
                                              SWS_FAST_BILINEAR, NULL, NULL, NULL);
    assert(scale);
    uint8_t y[512], u[128], v[128], rgba[2048];
    memset(y, 100, sizeof y);
    memset(u, 90, sizeof u);
    memset(v, 200, sizeof v);
    const uint8_t *src[] = {y, u, v, NULL};
    uint8_t *dst[] = {rgba, NULL, NULL, NULL};
    /* Reuse the same context across metadata changes, including a return to defaults. */
    const int cases[][5] = {
        {AVCOL_SPC_BT709, AVCOL_RANGE_MPEG, 227, 68, 18},
        {AVCOL_SPC_BT709, AVCOL_RANGE_JPEG, 213, 73, 29},
        {AVCOL_SPC_UNSPECIFIED, AVCOL_RANGE_UNSPECIFIED, 213, 54, 21},
    };
    for (unsigned i = 0; i < sizeof cases / sizeof *cases; ++i) {
        AVFrame frame = {.colorspace = cases[i][0], .color_range = cases[i][1]};
        assert(configure_rgb(scale, &frame) >= 0);
        assert(sws_scale(scale, src, (int[4]){32, 16, 16}, 0, 16, dst, (int[4]){128}) == 16);
        for (int j = 0; j < 3; ++j) assert(abs(rgba[j] - cases[i][j + 2]) <= 3);
    }
    assert(configure_rgb(scale, &(AVFrame){.colorspace = AVCOL_SPC_BT2020_CL}) < 0);
    sws_freeContext(scale);
}
