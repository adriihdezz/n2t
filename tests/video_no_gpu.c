/* Fail both hardware devices in order during a VA-API preferred replay. */
#include <assert.h>
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <stdlib.h>

static int attempts;

int __wrap_av_hwdevice_ctx_create(AVBufferRef **ctx, enum AVHWDeviceType type, const char *device,
                                  AVDictionary *opts, int flags)
{
    (void)ctx;
    (void)device;
    (void)opts;
    (void)flags;
    assert(!getenv("N2T_VIDEO_DECODER"));
    assert(attempts < 2 && type == (attempts ? AV_HWDEVICE_TYPE_CUDA : AV_HWDEVICE_TYPE_VAAPI));
    ++attempts;
    return AVERROR_EXTERNAL;
}

int __real_avcodec_open2(AVCodecContext *, const AVCodec *, AVDictionary **);
int __wrap_avcodec_open2(AVCodecContext *ctx, const AVCodec *codec, AVDictionary **opts)
{
    assert(attempts == 2);
    return __real_avcodec_open2(ctx, codec, opts);
}
