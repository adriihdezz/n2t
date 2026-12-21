// One H.264 access unit per record over a bidirectional pipe. See remote-game-benchmark.md.
#include "game-scene.h"
#ifdef N2T_VIDEO_SOURCE
#include "game-source.h"
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
#include <poll.h>
#include <stdatomic.h>
#include <string.h>
#include <unistd.h>

enum { BITS = 21, BLOCK = 16, MAX_PACKET = 4 * 1024 * 1024, WINDOW = 3, ACK = 255 };

static void require(bool ok, const char *message)
{
    if (!ok) {
        fprintf(stderr, "video benchmark: %s\n", message);
        exit(1);
    }
}

static void av_check(int rc)
{
    if (rc < 0) {
        fprintf(stderr, "video benchmark: %s\n", av_err2str(rc));
        exit(1);
    }
}

// Complementary rows make an unreadable block a trial failure even after RGB ↔ YUV.
static void stamp(SDL_Surface *screen, unsigned code)
{
    for (int bit = 0; bit < BITS; bit++) {
        for (int row = 0; row < 2; row++) {
            Uint8 level = ((code >> bit) ^ row) & 1 ? 255 : 0;
            SDL_Rect rect = {bit * BLOCK, row * BLOCK, BLOCK, BLOCK};
            check(SDL_FillSurfaceRect(screen, &rect, SDL_MapSurfaceRGB(screen, level, level, level)));
        }
    }
}

static unsigned read_code(SDL_Renderer *renderer)
{
    SDL_Rect rect = {0, 0, BITS * BLOCK, 2 * BLOCK};
    SDL_Surface *raw = SDL_RenderReadPixels(renderer, &rect);
    check(raw != NULL);
    SDL_Surface *pixels = SDL_ConvertSurface(raw, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(raw);
    check(pixels != NULL);
    unsigned code = 0;
    for (int bit = 0; bit < BITS; bit++) {
        int levels[2] = {0};
        for (int row = 0; row < 2; row++) {
            for (int y = 4; y < 12; y++) {
                const Uint8 *line = (Uint8 *)pixels->pixels + (row * BLOCK + y) * pixels->pitch;
                for (int x = 4; x < 12; x++)
                    levels[row] += line[4 * (bit * BLOCK + x) + 1];
            }
        }
        int contrast = levels[0] - levels[1];
        require(abs(contrast) >= 100 * 64, "ambiguous marker");
        if (contrast > 0) code |= 1u << bit;
    }
    SDL_DestroySurface(pixels);
    return code;
}

static int remaining_ms(Uint64 deadline, const char *error)
{
    Uint64 now = SDL_GetTicksNS();
    require(now < deadline, error);
    return (deadline - now + SDL_NS_PER_MS - 1) / SDL_NS_PER_MS;
}

static void write_video(const void *data, size_t size, Uint64 deadline)
{
    const Uint8 *bytes = data;
    struct pollfd output = {.fd = STDOUT_FILENO, .events = POLLOUT};
    while (size) {
        int timeout = remaining_ms(deadline, "video write timed out");
        ssize_t n = write(output.fd, bytes, size);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            int ready = poll(&output, 1, timeout);
            if (ready < 0 && errno == EINTR) continue;
            require(ready >= 0, "video poll failed");
            continue;
        }
        require(n > 0, "video write failed");
        bytes += n;
        size -= n;
    }
}

static void host(const char *name, const char *socket)
{
    bool nvenc = !strcmp(name, "h264_nvenc");
    require(nvenc || !strcmp(name, "libx264"), "unknown encoder");
    const AVCodec *codec = avcodec_find_encoder_by_name(name);
    require(codec != NULL, "encoder unavailable");
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    AVFrame *frame = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    require(ctx && frame && packet, "allocation failed");
    ctx->width = W;
    ctx->height = H;
    ctx->time_base = (AVRational){1, 60};
    ctx->framerate = (AVRational){60, 1};
    ctx->pix_fmt = AV_PIX_FMT_YUV420P;
    ctx->bit_rate = ctx->rc_max_rate = 12000000;
    // A one-frame VBV made x264 erase entire marker rows on this texture.
    ctx->rc_buffer_size = nvenc ? 200000 : 1200000;
    ctx->gop_size = 60;
    ctx->max_b_frames = 0;
    av_check(av_opt_set(ctx->priv_data, "preset", nvenc ? "p4" : "superfast", 0));
    av_check(av_opt_set(ctx->priv_data, "tune", nvenc ? "ull" : "zerolatency", 0));
    if (nvenc) {
        av_check(av_opt_set(ctx->priv_data, "rc", "cbr", 0));
        av_check(av_opt_set_int(ctx->priv_data, "rc-lookahead", 0, 0));
        av_check(av_opt_set_int(ctx->priv_data, "zerolatency", 1, 0));
        av_check(av_opt_set_int(ctx->priv_data, "delay", 0, 0));
    } else {
        // Spread refresh over P frames instead of sending a large IDR every second.
        av_check(av_opt_set_int(ctx->priv_data, "intra-refresh", 1, 0));
    }
    av_check(avcodec_open2(ctx, codec, NULL));
    frame->width = W;
    frame->height = H;
    frame->format = ctx->pix_fmt;
    av_check(av_frame_get_buffer(frame, 32));
    struct SwsContext *convert = sws_getContext(W, H, AV_PIX_FMT_BGRA, W, H, ctx->pix_fmt,
                                                SWS_FAST_BILINEAR, NULL, NULL, NULL);
    require(convert != NULL, "color conversion unavailable");
    SDL_Surface *screen = SDL_CreateSurface(W, H, SDL_PIXELFORMAT_BGRA32);
    check(screen != NULL);
#ifdef N2T_VIDEO_SOURCE
    if (socket) source_open(socket);
#else
    require(!socket, "rebuild with N2T_VIDEO_SOURCE to use a socket");
#endif
    SDL_Surface *map = socket ? NULL : game_map(screen->format);
    int flags = fcntl(STDOUT_FILENO, F_GETFL);
    require(flags >= 0 && fcntl(STDOUT_FILENO, F_SETFL, flags | O_NONBLOCK) == 0,
            "cannot set nonblocking video output");
    const Uint64 timeout = 5 * SDL_NS_PER_SECOND;
    struct pollfd control = {.fd = STDIN_FILENO, .events = POLLIN};
    Uint64 start = SDL_GetTicksNS();
    unsigned input = 0, outstanding = 0;
    Uint64 max_credit = 0, max_source = 0, max_encode = 0, max_write = 0;
    for (unsigned tick = 1; tick <= 65535; tick++) {
        if (!socket) {
            Uint64 due = start + (tick - 1ULL) * SDL_NS_PER_SECOND / 60;
            Uint64 now = SDL_GetTicksNS();
            if (now < due) SDL_DelayNS(due - now);
        }
        Uint64 wait_start = SDL_GetTicksNS();
        for (;;) {
            int ms = outstanding == WINDOW ? remaining_ms(wait_start + timeout, "viewer stalled") : 0;
            int ready = poll(&control, 1, ms);
            if (ready < 0 && errno == EINTR) continue;
            require(ready >= 0, "input poll failed");
            if (!ready) {
                require(outstanding < WINDOW, "viewer stalled");
                break;
            }
            Uint8 key;
            require(read(STDIN_FILENO, &key, 1) == 1, "input pipe closed early");
            if (key == ACK) {
                require(outstanding > 0, "unexpected frame acknowledgement");
                if (outstanding == WINDOW) {
                    Uint64 waited = SDL_GetTicksNS() - wait_start;
                    max_credit = SDL_max(max_credit, waited);
                }
                outstanding--;
                continue;
            }
            if (!key) {
                require(input == 20, "incomplete input sequence");
                fprintf(stderr, "host max ms credit=%.3f source=%.3f encode=%.3f write=%.3f\n",
                        max_credit / 1e6, max_source / 1e6, max_encode / 1e6, max_write / 1e6);
                return;
            }
            require(key == input + 1 && key <= 20, "invalid input sequence");
            input = key;
#ifdef N2T_VIDEO_SOURCE
            if (socket) source_key(key);
#endif
        }
        Uint64 source_start = SDL_GetTicksNS();
        unsigned code;
#ifdef N2T_VIDEO_SOURCE
        if (socket) {
            code = source_frame(screen);
            unsigned captured = code >> 5;
            require(captured >= tick && captured <= 65535 && (code & 31) <= input,
                    "invalid source marker");
            tick = captured;
        } else
#endif
        {
            // After a credit stall, sample the current scene instead of encoding a stale tick.
            unsigned current = 1 + (source_start - start) * 60 / SDL_NS_PER_SECOND;
            tick = SDL_max(tick, current);
            require(tick <= 65535, "tick limit exceeded");
            game_pan(map, screen, tick);
            code = (tick << 5) | input;
        }
        stamp(screen, code);
        Uint64 encode_start = SDL_GetTicksNS();
        max_source = SDL_max(max_source, encode_start - source_start);
        av_check(av_frame_make_writable(frame));
        const uint8_t *src[] = {screen->pixels};
        require(sws_scale(convert, src, &screen->pitch, 0, H, frame->data, frame->linesize) == H,
                "incomplete frame conversion");
        frame->pts = tick;
        av_check(avcodec_send_frame(ctx, frame));
        av_check(avcodec_receive_packet(ctx, packet));
        require(packet->pts == tick && packet->size > 0 && packet->size <= MAX_PACKET,
                "expected one bounded access unit for the current tick");
        uint32_t header[] = {htonl(packet->size), htonl(code)};
        Uint64 write_start = SDL_GetTicksNS();
        max_encode = SDL_max(max_encode, write_start - encode_start);
        write_video(header, sizeof header, write_start + timeout);
        write_video(packet->data, packet->size, write_start + timeout);
        Uint64 written = SDL_GetTicksNS();
        max_write = SDL_max(max_write, written - write_start);
        av_packet_unref(packet);
        outstanding++;
        if (!socket) tick = SDL_max(tick, (written - start) * 60 / SDL_NS_PER_SECOND);
    }
    require(false, "tick limit exceeded");
}

static _Atomic unsigned long long received, sent;
static atomic_bool finished;

static int inject(void *data)
{
    FILE *trace = data;
    Uint64 due = SDL_GetTicksNS() + SDL_NS_PER_SECOND;
    for (int i = 0; i <= 24; i++, due += 250000000) {
        Uint64 now;
        while ((now = SDL_GetTicksNS()) < due) SDL_DelayNS(due - now);
        if (i == 0 || i == 20)
            fprintf(trace, "bytes %llu %llu %llu\n", (unsigned long long)now, received, sent);
        if (i < 20) {
            Uint8 key = i + 1;
            now = SDL_GetTicksNS();
            require(write(STDOUT_FILENO, &key, 1) == 1, "input write failed");
            sent++;
            fprintf(trace, "key %llu %u %llu\n", (unsigned long long)now, key,
                    (unsigned long long)due);
        }
    }
    finished = true;
    return 0;
}

static enum AVPixelFormat vaapi_format(AVCodecContext *ctx, const enum AVPixelFormat *formats)
{
    (void)ctx;
    for (; *formats != AV_PIX_FMT_NONE; formats++)
        if (*formats == AV_PIX_FMT_VAAPI) return *formats;
    return AV_PIX_FMT_NONE;
}

static void viewer(const char *decoder)
{
    bool vaapi = !strcmp(decoder, "vaapi");
    require(vaapi || !strcmp(decoder, "software"), "unknown decoder");
    FILE *trace = fopen("trace", "wx");
    require(trace != NULL, "cannot create trace");
    setlinebuf(trace);
    check(SDL_Init(SDL_INIT_VIDEO));
    SDL_Window *window = SDL_CreateWindow("Video probe", W, H, SDL_WINDOW_HIDDEN);
    check(window != NULL);
    SDL_Renderer *renderer = SDL_CreateRenderer(window, NULL);
    check(renderer != NULL);
    fprintf(stderr, "SDL renderer %s\n", SDL_GetRendererName(renderer));
    SDL_Texture *texture = SDL_CreateTexture(renderer, vaapi ? SDL_PIXELFORMAT_NV12 : SDL_PIXELFORMAT_IYUV,
                                             SDL_TEXTUREACCESS_STREAMING, W, H);
    check(texture != NULL);
    const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_H264);
    require(codec != NULL, "H.264 decoder unavailable");
    AVCodecContext *ctx = avcodec_alloc_context3(codec);
    AVFrame *decoded = av_frame_alloc(), *download = av_frame_alloc();
    AVPacket *packet = av_packet_alloc();
    require(ctx && decoded && download && packet, "allocation failed");
    ctx->max_pixels = W * 1088;
    ctx->thread_type = FF_THREAD_SLICE;
    ctx->thread_count = 4;
    ctx->err_recognition = AV_EF_EXPLODE;
    if (vaapi) {
        av_check(av_hwdevice_ctx_create(&ctx->hw_device_ctx, AV_HWDEVICE_TYPE_VAAPI, NULL, NULL, 0));
        ctx->get_format = vaapi_format;
    }
    av_check(avcodec_open2(ctx, codec, NULL));
    SDL_Thread *thread = NULL;
    bool closing = false;
    unsigned previous = 0;
    Uint64 max_read = 0, max_render = 0;
    for (;;) {
        Uint64 read_start = SDL_GetTicksNS();
        uint32_t header[2];
        size_t n = fread(header, 1, sizeof header, stdin);
        if (!n && feof(stdin)) break;
        require(n == sizeof header, "truncated video header");
        unsigned size = ntohl(header[0]);
        require(size > 0 && size <= MAX_PACKET, "invalid video size");
        av_check(av_new_packet(packet, size));
        require(fread(packet->data, size, 1, stdin) == 1, "truncated access unit");
        Uint64 arrival = SDL_GetTicksNS();
        if (previous) max_read = SDL_max(max_read, arrival - read_start);
        received += sizeof header + size;
        av_check(avcodec_send_packet(ctx, packet));
        av_packet_unref(packet);
        av_check(avcodec_receive_frame(ctx, decoded));
        require(decoded->width == W && decoded->height == H, "unexpected frame size");
        if (vaapi) {
            require(decoded->format == AV_PIX_FMT_VAAPI, "hardware decode required");
            av_check(av_hwframe_transfer_data(download, decoded, 0));
            require(download->format == AV_PIX_FMT_NV12, "expected NV12");
            check(SDL_UpdateNVTexture(texture, NULL, download->data[0], download->linesize[0],
                                      download->data[1], download->linesize[1]));
            av_frame_unref(download);
        } else {
            require(decoded->format == AV_PIX_FMT_YUV420P, "expected YUV420P");
            check(SDL_UpdateYUVTexture(texture, NULL, decoded->data[0], decoded->linesize[0],
                                       decoded->data[1], decoded->linesize[1],
                                       decoded->data[2], decoded->linesize[2]));
        }
        av_frame_unref(decoded);
        check(SDL_RenderTexture(renderer, texture, NULL, NULL));
        unsigned code = read_code(renderer);
        Uint64 observed = SDL_GetTicksNS();
        unsigned tick = code >> 5, input = code & 31;
        require(code == ntohl(header[1]) && tick > previous && input <= 20, "marker mismatch");
        fprintf(trace, "frame %llu %u %u\n", (unsigned long long)observed, tick, input);
        if (!thread) {
            thread = SDL_CreateThread(inject, "video-keys", trace);
            check(thread != NULL);
        }
        check(SDL_RenderPresent(renderer));
        Uint64 rendered = SDL_GetTicksNS() - arrival;
        if (previous) max_render = SDL_max(max_render, rendered);
        previous = tick;
        if (!closing) {
            closing = finished;
            Uint8 reply = closing ? 0 : ACK;
            require(write(STDOUT_FILENO, &reply, 1) == 1, "acknowledgement failed");
            sent++;
        }
    }
    require(closing, "video ended early");
    SDL_WaitThread(thread, NULL);
    require(fclose(trace) == 0, "trace write failed");
    fprintf(stderr, "viewer max ms after first frame read=%.3f decode_render=%.3f\n",
            max_read / 1e6, max_render / 1e6);
}

int main(int argc, char **argv)
{
    require(argc == 3 || (argc == 4 && !strcmp(argv[1], "host")),
            "expected host ENCODER [SOCKET] or viewer DECODER");
    av_log_set_level(AV_LOG_WARNING);
    if (!strcmp(argv[1], "host")) host(argv[2], argc == 4 ? argv[3] : NULL);
    else if (!strcmp(argv[1], "viewer")) viewer(argv[2]);
    else require(false, "unknown role");
    return 0;
}
