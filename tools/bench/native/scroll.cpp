#include "common.hpp"
#include <lz4.h>
#include <zstd.h>
#include <glib.h>
extern "C" {
#include "pdf_core.h"
#include "n2t_compress.h"
}

namespace
{
constexpr int width = 960, height = 768, stride = width * 4, bytes = height * stride;
constexpr int steps = 12, rounds = 30;
constexpr int tile_header = N2T_HEADER_SIZE + N2T_PDF_TILE_OVERHEAD;
constexpr int copy_header = 12 + 4; // RFC 6143 rectangle header and source coordinates.

struct Tile {
    int offset;
    string pixels;
};

struct Frame {
    int dy;
    string rgba;
    vector<Tile> dirty;
};

int capture(void *ctx, const n2t_raster_tile *tile)
{
    auto &tiles = *static_cast<vector<Tile> *>(ctx);
    tiles.push_back({tile->y * stride + tile->x * 4,
                     string(reinterpret_cast<const char *>(tile->pixels.data), tile->pixels.len)});
    return 0;
}

vector<Frame> render(int step)
{
    n2t_pdf_view view{};
    unique_ptr<n2t_pdf_view, decltype(&n2t_pdf_free)> cleanup(&view, n2t_pdf_free);
    require(!n2t_pdf_open(&view, (root / "docs/paper/n2t-paper.pdf").c_str(), nullptr), "open PDF");
    require(!n2t_pdf_resize(&view, width, height), "resize PDF");
    n2t_pdf_reset(&view);
    n2t_pdf_zoom(&view, 1.5);
    n2t_pdf_scroll(&view, 0, -height);
    vector<Frame> frames;
    for (int i = 0; i <= 2 * steps; ++i) {
        int dy = !i ? 0 : i <= steps ? step : -step;
        double y = view.center_y;
        n2t_pdf_scroll(&view, 0, dy);
        require(abs((view.center_y - y) * view.zoom - dy) < 1e-6, "clamped scroll");
        Frame frame{dy, {}, {}};
        require(n2t_pdf_render(&view, N2T_MAX_PAYLOAD_LEN, capture, &frame.dirty) >= 0, "render PDF");
        frame.rgba.assign(reinterpret_cast<const char *>(view.previous), bytes);
        frames.push_back(move(frame));
    }
    return frames;
}

enum Mode { full, copy_rect, dirty_tiles };

struct Replay {
    Mode mode;
    bool lz4;
    vector<double> encode, decode;
    double cpu = 0;
    J sizes, samples;
    int copies = 0;

    Replay(Mode m, bool l) : mode(m), lz4(l) {}

    void run(const vector<Frame> &frames, bool warmup)
    {
        auto compress = lz4 ? n2t_compress_lz4 : n2t_compress_zstd;
        auto decompress = lz4 ? n2t_decompress_lz4 : n2t_decompress_zstd;
        string output = frames.front().rgba, packed(bytes * 2, 0);
        constexpr int row = N2T_PDF_TILE * 4, tile_bytes = row * N2T_PDF_TILE;
        static_assert(width % N2T_PDF_TILE == 0 && height % N2T_PDF_TILE == 0);
        char tile[tile_bytes];
        int lengths[bytes / tile_bytes];
        for (size_t i = 1; i < frames.size(); ++i) {
            const auto &f = frames[i];
            int shift = f.dy * stride;
            int src = max(shift, 0), dst = max(-shift, 0);
            clock_t start = clock();
            double a = now();
            int retained = 0;
            if (mode == copy_rect && abs(shift) < bytes &&
                !memcmp(frames[i - 1].rgba.data() + src, f.rgba.data() + dst, bytes - abs(shift)))
                retained = bytes - abs(shift);
            int edge = shift > 0 ? retained : 0;
            size_t count = mode == dirty_tiles ? f.dirty.size() : 1;
            int used = 0;
            for (size_t j = 0; j < count; ++j) {
                const char *data = mode == dirty_tiles ? f.dirty[j].pixels.data() : f.rgba.data() + edge;
                int n = compress(packed.data() + used, packed.size() - used, data,
                                 mode == dirty_tiles ? tile_bytes : bytes - retained);
                if (n <= 0)
                    throw runtime_error("compression failed");
                lengths[j] = n;
                used += n;
            }
            double b = now();
            if (retained)
                memmove(output.data() + dst, output.data() + src, retained);
            int pos = 0;
            for (size_t j = 0; j < count; ++j) {
                char *data = mode == dirty_tiles ? tile : output.data() + edge;
                int n = mode == dirty_tiles ? tile_bytes : bytes - retained;
                if (decompress(data, n, packed.data() + pos, lengths[j]) != n)
                    throw runtime_error("decompression failed");
                if (mode == dirty_tiles)
                    for (int k = 0; k < N2T_PDF_TILE; ++k)
                        memcpy(output.data() + f.dirty[j].offset + k * stride, tile + k * row, row);
                pos += lengths[j];
            }
            double c = now();
            double elapsed = (clock() - start) * 1e6 / CLOCKS_PER_SEC;
            require(output == f.rgba, "RGBA mismatch at frame " + to_string(i));
            Num wire = used + count * tile_header + (retained ? copy_header : 0);
            if (warmup) {
                sizes.append(wire);
                copies += retained != 0;
            } else {
                require(sizes[unsigned(i - 1)].asInt64() == wire, "wire size changed");
                encode.push_back((b - a) * 1e6);
                decode.push_back((c - b) * 1e6);
                cpu += elapsed;
                samples.append(arr({Num(llround((b - a) * 1e9)), Num(llround((c - b) * 1e9)), elapsed}));
            }
        }
    }

    J report() const
    {
        Num total = 0;
        for (auto &n : sizes)
            total += n.asInt64();
        auto us = [](double t) { return round(t * 1000) / 1000; };
        return obj({{"wire_bytes", total}, {"frame_bytes", sizes}, {"copies", copies},
                    {"encode_us", us(median(encode))}, {"encode_p95_us", us(::rank(encode, 95))},
                    {"decode_us", us(median(decode))}, {"decode_p95_us", us(::rank(decode, 95))},
                    {"cpu_us_per_frame", us(cpu / encode.size())}, {"exact_frames", Num(encode.size())},
                    {"samples_encode_ns_decode_ns_cpu_us", samples}});
    }
};
} // namespace

int main()
try {
    J report = obj({{"width", width}, {"height", height}, {"rounds", rounds},
                    {"frames", 2 * steps}, {"lz4", LZ4_versionString()}, {"zstd", ZSTD_versionString()}});
    for (int step : {16, 48, 120, height}) {
        auto frames = render(step);
        Replay runs[] = {{full, false}, {copy_rect, false}, {full, true}, {copy_rect, true},
                         {dirty_tiles, false}};
        Strings names = {"full_zstd", "copy_zstd", "full_lz4", "copy_lz4", "dirty_zstd"};
        for (int r = 0; r <= rounds; ++r)
            for (size_t i = 0; i < names.size(); ++i)
                runs[(i + r) % names.size()].run(frames, !r);
        for (size_t i = 0; i < names.size(); ++i)
            report["scroll"][to_string(step)][names[i]] = runs[i].report();
    }
    cout << json(report);
    return 0;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
