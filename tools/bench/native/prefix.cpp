#include "common.hpp"
#include <lz4.h>
#include <zstd.h>
extern "C" {
#include "picker_core.h"
int prefix_vt(const char *, void *, void (*)(void *, n2t_bytes));
}

namespace
{
void append_frame(void *ctx, n2t_bytes data)
{
    static_cast<Strings *>(ctx)->emplace_back(reinterpret_cast<const char *>(data.data), data.len);
}

Strings filtering()
{
    Strings frames;
    n2t_draw_builder draw{};
    require(!n2t_draw_builder_init(&draw), "builder init");
    unique_ptr<n2t_picker, decltype(&n2t_picker_destroy)> p(n2t_picker_create("Running"),
                                                            n2t_picker_destroy);
    require(bool(p), "picker init");
    n2t_picker_resize(p.get(), 800, 512, 8, 16);
    Strings apps = {"terminal", "editor", "files", "web", "board", "picker"};
    for (int i = 0; i < 240; ++i) {
        string label = apps[i % apps.size()] + " " + to_string(i);
        string path = "/home/user/projects/" + to_string(i * 7919);
        require(!n2t_picker_add(p.get(), label.c_str(), path.c_str()), "picker add");
    }
    auto render = [&] {
        require(!n2t_picker_render(p.get(), &draw), "picker render");
        n2t_bytes data{};
        require(!n2t_draw_builder_finish(&draw, &data), "picker DRAW");
        append_frame(&frames, data);
        n2t_draw_builder_reset(&draw);
    };
    require(n2t_picker_handle_text(p.get(), {"/", 1}) == N2T_PICKER_REDRAW, "search");
    render();
    n2t_key_event backspace{42, 0, N2T_KEY_ACTION_PRESS};
    for (auto &app : apps) {
        for (char c : app) {
            require(n2t_picker_handle_text(p.get(), {&c, 1}) == N2T_PICKER_REDRAW, "filter");
            render();
        }
        for (size_t i = 0; i < app.size(); ++i) {
            require(n2t_picker_handle_key(p.get(), &backspace) == N2T_PICKER_REDRAW, "backspace");
            render();
        }
    }
    n2t_draw_builder_free(&draw);
    return frames;
}

size_t check_zstd(size_t n)
{
    if (ZSTD_isError(n))
        throw runtime_error(ZSTD_getErrorName(n));
    return n;
}

constexpr int rounds = 30;
enum Codec { raw, lz4, zstd, prefix, ldm };

struct Replay {
    Codec codec;
    unique_ptr<ZSTD_CCtx, decltype(&ZSTD_freeCCtx)> enc{nullptr, ZSTD_freeCCtx};
    unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> dec{nullptr, ZSTD_freeDCtx};
    vector<double> encode, decode, cpu;
    vector<size_t> sizes;
    size_t base = 0, workspace = 0;

    Replay(Codec c) : codec(c)
    {
        if (codec < zstd)
            return;
        enc.reset(ZSTD_createCCtx());
        dec.reset(ZSTD_createDCtx());
        require(enc && dec, "Zstd allocation");
        check_zstd(ZSTD_CCtx_setParameter(enc.get(), ZSTD_c_compressionLevel, 1));
        if (codec == ldm)
            check_zstd(ZSTD_CCtx_setParameter(enc.get(), ZSTD_c_enableLongDistanceMatching, 1));
    }

    void run(const Strings &frames, size_t capacity, bool warmup)
    {
        string packed(max<size_t>(ZSTD_compressBound(capacity), LZ4_compressBound(capacity)), 0);
        string previous(capacity, 0), output(capacity, 0);
        if (warmup) {
            encode.reserve(rounds * frames.size());
            decode.reserve(rounds * frames.size());
            sizes.resize(frames.size());
        }
        clock_t start = clock();
        for (size_t i = 0; i < frames.size(); ++i) {
            const auto &src = frames[i];
            size_t n = src.size(), len = n, got = n;
            bool delta = codec >= prefix && i;
            double a = now();
            if (codec == raw)
                memcpy(packed.data(), src.data(), n);
            else if (codec == lz4)
                len = LZ4_compress_default(src.data(), packed.data(), n, packed.size());
            else {
                if (delta)
                    check_zstd(
                        ZSTD_CCtx_refPrefix(enc.get(), frames[i - 1].data(), frames[i - 1].size()));
                len = check_zstd(
                    ZSTD_compress2(enc.get(), packed.data(), packed.size(), src.data(), n));
            }
            double b = now();
            if (!len || len > packed.size())
                throw runtime_error("invalid compressed length");
            if (codec == raw)
                memcpy(output.data(), packed.data(), len);
            else if (codec == lz4)
                got = LZ4_decompress_safe(packed.data(), output.data(), len, n);
            else {
                if (delta)
                    check_zstd(
                        ZSTD_DCtx_refPrefix(dec.get(), previous.data(), frames[i - 1].size()));
                got = check_zstd(
                    ZSTD_decompressDCtx(dec.get(), output.data(), n, packed.data(), len));
            }
            double c = now();
            if (got != n || memcmp(output.data(), src.data(), n))
                throw runtime_error("DRAW mismatch at frame " + to_string(i));
            if (delta)
                base = max(base, frames[i - 1].size());
            previous.swap(output);
            if (warmup)
                sizes[i] = len;
            else if (sizes[i] != len)
                throw runtime_error("inconsistent compressed size");
            if (!warmup) {
                encode.push_back((b - a) * 1e6);
                decode.push_back((c - b) * 1e6);
            }
            if (enc)
                workspace =
                    max(workspace, ZSTD_sizeof_CCtx(enc.get()) + ZSTD_sizeof_DCtx(dec.get()));
        }
        if (!warmup)
            cpu.push_back((clock() - start) * 1e6 / CLOCKS_PER_SEC);
    }

    J report() const
    {
        auto us = [](double v) { return round(v * 1000) / 1000; };
        J samples;
        for (auto n : sizes)
            samples["frame_bytes"].append(Num(n));
        for (auto t : encode)
            samples["encode_ns"].append(Num(llround(t * 1000)));
        for (auto t : decode)
            samples["decode_ns"].append(Num(llround(t * 1000)));
        for (auto t : cpu)
            samples["round_cpu_us"].append(t);
        return obj(
            {{"samples", samples},
             {"bytes", accumulate(sizes.begin(), sizes.end(), Num(0))},
             {"encode_us", us(median(encode))},
             {"encode_p95_us", us(::rank(encode, 95))},
             {"decode_us", us(median(decode))},
             {"decode_p95_us", us(::rank(decode, 95))},
             {"cpu_us_per_frame", us(accumulate(cpu.begin(), cpu.end(), 0.) / encode.size())},
             {"context_bytes", Num(workspace)},
             {"base_bytes_per_end", Num(base)}});
    }
};

J compare(const Strings &frames)
{
    require(frames.size() > 1, "short replay");
    size_t capacity = 0;
    for (auto &frame : frames) {
        require(!frame.empty() && frame.size() < LZ4_MAX_INPUT_SIZE, "invalid DRAW size");
        capacity = max(capacity, frame.size());
    }
    Replay runs[] = {raw, lz4, zstd, prefix, ldm};
    Strings names = {"raw", "lz4", "zstd", "prefix", "prefix_ldm"};
    for (int r = 0; r <= rounds; ++r)
        for (size_t i = 0; i < names.size(); ++i)
            runs[(i + r) % names.size()].run(frames, capacity, !r);
    Num baseline = 0;
    for (size_t i = 0; i < frames.size(); ++i)
        baseline += min(frames[i].size(), runs[zstd].sizes[i]);
    J result = obj({{"frames", Num(frames.size())}, {"min_raw_zstd_bytes", baseline}});
    for (size_t i = 0; i < names.size(); ++i)
        result[names[i]] = runs[i].report();
    return result;
}
} // namespace

int main()
try {
    J report =
        obj({{"rounds", rounds}, {"zstd", ZSTD_versionString()}, {"lz4", LZ4_versionString()}});
    for (string workload : {"typing", "scrolling", "filtering", "resize"}) {
        Strings frames;
        if (workload == "filtering")
            frames = filtering();
        else
            require(!prefix_vt(workload.c_str(), &frames, append_frame), "terminal replay");
        report[workload] = compare(frames);
    }
    cout << json(report);
    return 0;
} catch (const exception &e) {
    cerr << e.what() << "\n";
    return 1;
}
