#include "n2t_compress.h"
#include "n2t_draw.h"
#include "n2t_frame.h"
#include "n2t_ring.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <zstd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do {                                                      \
    if (!(expr)) {                                                            \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr);     \
        exit(EXIT_FAILURE);                                                   \
    }                                                                         \
} while (0)

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
enum { BOTH = N2T_FLAG_COMPRESSED_LZ4 | N2T_FLAG_COMPRESSED_ZSTD };

static void test_ring(void)
{
    n2t_buf b;
    uint8_t stream[4096];
    for (size_t i = 0; i < sizeof stream; ++i)
        stream[i] = (uint8_t)(i * 37 + i / 256);

    CHECK(n2t_buf_init(&b, 513) == 0);
    CHECK(!b.data && !n2t_buf_peek(&b));
    CHECK(n2t_buf_reserve(&b, 0) == 0);
    CHECK(n2t_buf_write(&b, NULL, 0) == 0);
    CHECK(n2t_buf_consume(&b, 0) == 0);
    CHECK(n2t_buf_reserve(&b, 100) == 0);
    CHECK(b.cap >= 100 && !n2t_buf_len(&b));
    CHECK(n2t_buf_write(&b, stream, 100) == 0);
    CHECK(n2t_buf_consume(&b, 17) == 0);
    n2t_buf_compact(&b);
    CHECK(b.off == 0 && n2t_buf_len(&b) == 83);
    CHECK(memcmp(n2t_buf_peek(&b), stream + 17, 83) == 0);
    CHECK(n2t_buf_reserve(&b, 430) == 0);
    CHECK(b.cap - b.off - b.len >= 430 && b.cap <= b.limit);
    CHECK(n2t_buf_write(&b, stream + 100, 430) == 0);
    CHECK(n2t_buf_reserve(&b, SIZE_MAX) == -EMSGSIZE);
    CHECK(n2t_buf_write(&b, stream, 1) == -EMSGSIZE);
    CHECK(n2t_buf_consume(&b, 514) == -EINVAL);
    CHECK(n2t_buf_len(&b) == 513 && !memcmp(n2t_buf_peek(&b), stream + 17, 513));
    n2t_buf_clear(&b);
    CHECK(!n2t_buf_len(&b) && !n2t_buf_peek(&b));

    /* Keep an unread tail while repeatedly exhausting contiguous space. */
    size_t first = 0, end = 0;
    while (end < sizeof stream) {
        size_t chunk = 29 + end % 71;
        if (chunk > sizeof stream - end) chunk = sizeof stream - end;
        CHECK(n2t_buf_write(&b, stream + end, chunk) == 0);
        end += chunk;
        CHECK(n2t_buf_len(&b) == end - first);
        CHECK(!memcmp(n2t_buf_peek(&b), stream + first, end - first));
        size_t take = (end - first) / 3;
        CHECK(n2t_buf_consume(&b, take) == 0);
        first += take;
        CHECK(n2t_buf_len(&b) == end - first);
        CHECK(!memcmp(n2t_buf_peek(&b), stream + first, end - first));
    }
    CHECK(n2t_buf_consume(&b, end - first) == 0);
    CHECK(!n2t_buf_peek(&b));
    n2t_buf_free(&b);
    CHECK(!b.data && !b.cap && !b.len && !b.off && !b.limit);
    n2t_buf_free(&b);
}

/* A short write followed by an equal append keeps the backlog constant. */
static void test_short_writes(void)
{
    enum { BACKLOG = 65536, CHUNK = 256 };
    uint8_t stream[2 * BACKLOG];
    for (size_t i = 0; i < sizeof stream; ++i)
        stream[i] = (uint8_t)(i * 37 + i / 251);
    for (size_t limit = BACKLOG; limit <= 2 * BACKLOG; limit *= 2) {
        n2t_buf b;
        CHECK(n2t_buf_init(&b, limit) == 0);
        CHECK(n2t_buf_write(&b, stream, BACKLOG) == 0);
        size_t compactions = 0;
        for (size_t i = 0; i < BACKLOG; i += CHUNK) {
            CHECK(!memcmp(n2t_buf_peek(&b), stream + i, CHUNK));
            CHECK(n2t_buf_consume(&b, CHUNK) == 0);
            CHECK(n2t_buf_write(&b, stream + BACKLOG + i, CHUNK) == 0);
            CHECK(b.len == BACKLOG && b.cap <= limit);
            if (!b.off) ++compactions;
        }
        CHECK(!memcmp(n2t_buf_peek(&b), stream + BACKLOG, BACKLOG));
        if (limit > BACKLOG) CHECK(compactions <= 8);
        n2t_buf_free(&b);
    }
}

static const struct {
    n2t_header h;
    const char *data;
} frames[] = {
    {{8, N2T_OP_PING, 0, 0}, "abc\0defg"},
    {{0, N2T_OP_SESSION_LIST, 0, 0}, NULL},
    {{16, N2T_OP_RASTER_TILE, N2T_FLAG_COMPRESSED_LZ4, 0xabcdef01}, "0123456789abcdef"},
    {{8, N2T_OP_FRAME_COMMIT, N2T_FLAG_END_OF_FRAME, 42}, "abcdefgh"}
};

static void check_pop(n2t_frame_reader *r, size_t index)
{
    n2t_header h;
    const uint8_t *data;
    size_t len;
    int rc = n2t_frame_reader_pop(r, &h, &data, &len);
    if (index == COUNT(frames)) {
        CHECK(rc == 0);
        return;
    }
    CHECK(rc == 1);
    const n2t_header *want = &frames[index].h;
    CHECK(h.opcode == want->opcode && h.flags == want->flags);
    CHECK(h.target_id == want->target_id && h.payload_len == want->payload_len);
    CHECK(len == want->payload_len);
    if (len) CHECK(!memcmp(data, frames[index].data, len));
}

static void test_frames(void)
{
    n2t_frame_writer w;
    n2t_frame_reader r;
    size_t total = 0;
    for (size_t i = 0; i < COUNT(frames); ++i)
        total += N2T_HEADER_SIZE + frames[i].h.payload_len;
    CHECK(n2t_frame_writer_init(&w, total) == 0);
    CHECK(n2t_frame_reader_init(&r, total) == 0);
    for (size_t i = 0; i < COUNT(frames); ++i) {
        const n2t_header *h = &frames[i].h;
        CHECK(n2t_frame_writer_append(&w, h->opcode, h->flags, h->target_id,
                                      frames[i].data, h->payload_len) == 0);
    }
    CHECK(n2t_frame_writer_append(&w, N2T_OP_SESSION_LIST, 0, 0, NULL, 0) == -EMSGSIZE);
    CHECK(n2t_buf_len(&w.buf) == total);
    const uint8_t *wire = n2t_buf_peek(&w.buf);
    CHECK(n2t_frame_reader_feed(&r, NULL, 0) == 0);
    size_t pos = 0;
    for (size_t i = 0; i < COUNT(frames); ++i) {
        size_t size = N2T_HEADER_SIZE + frames[i].h.payload_len;
        for (size_t j = 0; j < size; ++j) {
            CHECK(n2t_frame_reader_feed(&r, wire + pos++, 1) == 0);
            check_pop(&r, j + 1 == size ? i : COUNT(frames));
        }
    }
    for (int burst = 0; burst < 3; ++burst) {
        CHECK(n2t_frame_reader_feed(&r, wire, total) == 0);
        CHECK(n2t_frame_reader_feed(&r, wire, 1) == -EMSGSIZE);
        for (size_t i = 0; i < COUNT(frames); ++i) check_pop(&r, i);
        check_pop(&r, COUNT(frames));
    }
    /* Pop the first frame with the next header still split across feeds. */
    size_t split = N2T_HEADER_SIZE + frames[0].h.payload_len + 5;
    CHECK(n2t_frame_reader_feed(&r, wire, split) == 0);
    check_pop(&r, 0);
    check_pop(&r, COUNT(frames));
    CHECK(n2t_frame_reader_feed(&r, wire + split, total - split) == 0);
    for (size_t i = 1; i < COUNT(frames); ++i) check_pop(&r, i);
    n2t_frame_reader_free(&r);
    n2t_frame_writer_free(&w);
}

static void test_large_frame(void)
{
    const size_t len = N2T_MAX_PAYLOAD_LEN;
    const size_t total = N2T_HEADER_SIZE + len;
    uint8_t *src = malloc(len);
    CHECK(src);
    for (size_t i = 0; i < len; ++i) src[i] = (uint8_t)(i ^ (i >> 13));
    n2t_frame_writer w;
    n2t_frame_reader r;
    CHECK(n2t_frame_writer_init(&w, total) == 0);
    CHECK(n2t_frame_writer_append(&w, N2T_OP_RASTER_TILE, 0, 7, src, len) == 0);
    CHECK(w.buf.len == total);
    const uint8_t *wire = n2t_buf_peek(&w.buf);
    CHECK(n2t_frame_reader_init(&r, total - 1) == 0);
    CHECK(n2t_frame_reader_feed(&r, wire, N2T_HEADER_SIZE) == -EMSGSIZE);
    CHECK(!r.buf.len && !r.next_header);
    n2t_frame_reader_free(&r);

    CHECK(n2t_frame_reader_init(&r, total) == 0);
    for (size_t pos = 0; pos < total;) {
        size_t chunk = total - pos;
        if (chunk > 65537) chunk = 65537;
        CHECK(n2t_frame_reader_feed(&r, wire + pos, chunk) == 0);
        pos += chunk;
        if (pos < total) check_pop(&r, COUNT(frames));
    }
    n2t_header h;
    const uint8_t *data;
    size_t size;
    CHECK(n2t_frame_reader_pop(&r, &h, &data, &size) == 1);
    CHECK(h.opcode == N2T_OP_RASTER_TILE && !h.flags && h.target_id == 7);
    CHECK(h.payload_len == len && size == len && !memcmp(data, src, len));
    n2t_frame_reader_free(&r);
    n2t_frame_writer_free(&w);
    free(src);
}

static void test_header_rules(void)
{
    static const struct { uint16_t opcode, flags; } invalid[] = {
        {UINT16_MAX, 0}, {N2T_OP_PING, 0x8000},
        {N2T_OP_PING, N2T_FLAG_COMPRESSED_LZ4},
        {N2T_OP_PING, N2T_FLAG_COMPRESSED_ZSTD},
        {N2T_OP_RASTER_TILE, BOTH}, {N2T_OP_DRAW_LIST, BOTH},
        {N2T_OP_DRAW_LIST, N2T_FLAG_COMPRESSED_LZ4},
        {N2T_OP_DRAW_LIST, N2T_FLAG_ZSTD_PREFIX},
        {N2T_OP_RASTER_TILE, N2T_FLAG_COMPRESSED_ZSTD | N2T_FLAG_ZSTD_PREFIX},
        {N2T_OP_GPU_LINK, 0}, {N2T_OP_GPU_READY, N2T_FLAG_HAS_FD},
        {N2T_OP_SHM_ATTACH, 0}, {N2T_OP_PING, N2T_FLAG_HAS_FD}
    };
    n2t_frame_writer w;
    n2t_frame_reader r;
    CHECK(n2t_frame_writer_init(&w, N2T_HEADER_SIZE) == 0);
    CHECK(n2t_frame_reader_init(&r, N2T_HEADER_SIZE) == 0);
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        uint16_t op = invalid[i].opcode, flags = invalid[i].flags;
        CHECK(n2t_frame_writer_append(&w, op, flags, 0, NULL, 0) == -EINVAL);
        uint8_t wire[N2T_HEADER_SIZE] = {0};
        wire[4] = (uint8_t)op;
        wire[5] = op >> 8;
        wire[6] = (uint8_t)flags;
        wire[7] = flags >> 8;
        CHECK(n2t_frame_reader_feed(&r, wire, sizeof wire) == -EINVAL);
        CHECK(!w.buf.len && !r.buf.len && !r.next_header);
    }
    CHECK(n2t_frame_writer_append(&w, N2T_OP_SHM_ATTACH, N2T_FLAG_HAS_FD,
                                  0, NULL, 0) == 0);
    CHECK(n2t_frame_reader_feed(&r, n2t_buf_peek(&w.buf), w.buf.len) == 0);
    n2t_frame_reader_free(&r);
    n2t_frame_writer_free(&w);
}

static void test_frame_errors(void)
{
    n2t_frame_writer w;
    n2t_frame_reader r;
    const size_t over = N2T_MAX_PAYLOAD_LEN + 1;
    CHECK(n2t_frame_writer_init(&w, over + N2T_HEADER_SIZE) == 0);
    CHECK(n2t_frame_reader_init(&r, over + N2T_HEADER_SIZE) == 0);
    uint8_t *src = calloc(over, 1);
    CHECK(src);
    CHECK(n2t_frame_writer_append(&w, N2T_OP_RASTER_TILE, 0, 1, src, over) == -EMSGSIZE);
    CHECK(n2t_frame_writer_append(&w, N2T_OP_RASTER_TILE, BOTH, 1, src, 1) == -EINVAL);
    CHECK(!n2t_buf_len(&w.buf));
    free(src);

    /* Forge invalid headers directly since the encoder rejects them. */
    uint8_t bad[N2T_HEADER_SIZE] = {0};
    for (unsigned i = 0; i < 4; ++i) bad[i] = (uint8_t)(over >> (8 * i));
    bad[4] = N2T_OP_PING;
    CHECK(n2t_frame_reader_feed(&r, bad, sizeof bad) == -EMSGSIZE);
    CHECK(!n2t_buf_len(&r.buf));
    uint8_t pair[2 * N2T_HEADER_SIZE] = {0};
    CHECK(n2t_encode_header(pair, N2T_HEADER_SIZE, &frames[1].h) == N2T_HEADER_SIZE);
    memcpy(pair + N2T_HEADER_SIZE, pair, N2T_HEADER_SIZE);
    /* Force compaction while completing a partial header before a bad one. */
    n2t_frame_reader_free(&r);
    CHECK(n2t_frame_reader_init(&r, sizeof pair) == 0);
    CHECK(n2t_frame_writer_append(&w, N2T_OP_PING, 0, 0, frames[0].data, 8) == 0);
    CHECK(n2t_frame_reader_feed(&r, n2t_buf_peek(&w.buf), w.buf.len) == 0);
    CHECK(n2t_frame_reader_feed(&r, pair, 4) == 0);
    check_pop(&r, 0);
    CHECK(r.buf.off == w.buf.len);
    pair[N2T_HEADER_SIZE + 6] = BOTH;
    CHECK(n2t_frame_reader_feed(&r, pair + 4, sizeof pair - 4) == -EINVAL);
    CHECK(!r.buf.off && !r.next_header && r.buf.len == 4);
    CHECK(!memcmp(n2t_buf_peek(&r.buf), pair, 4));
    CHECK(n2t_frame_reader_feed(&r, pair + 4, N2T_HEADER_SIZE - 4) == 0);
    check_pop(&r, 1);
    check_pop(&r, COUNT(frames));
    n2t_frame_reader_free(&r);
    n2t_frame_writer_free(&w);
}

static n2t_draw_command next_draw(n2t_draw_iter *it, uint16_t opcode, uint32_t len)
{
    n2t_draw_command cmd;
    CHECK(n2t_draw_iter_next(it, &cmd) == 1);
    CHECK(cmd.header.opcode == opcode && cmd.header.body_len == len);
    return cmd;
}

static void test_draw(void)
{
    const n2t_cell cells[] = {
        {1, 2, 0x112233ff, 0xabcdef00, N2T_CELL_STYLE_BOLD, {"A", 1}},
        {7, 9, 0x987654ff, 0x110022ff, N2T_CELL_STYLE_UNDERLINE, {"界", 3}}
    };
    uint8_t records[128];
    uint32_t used = 0;
    for (size_t i = 0; i < COUNT(cells); ++i) {
        int n = n2t_encode_cell(records + used, sizeof records - used, &cells[i]);
        CHECK(n > 0);
        used += n;
    }
    const n2t_draw_clear clear = {0x11223344};
    const n2t_draw_clip_push clip = {-7, 19, 800, 600};
    const n2t_draw_fill_rect fill = {4, -5, 23, 12, 0x12345678};
    const n2t_draw_rounded_rect round = {-3, 10, 52, 16, 3.25f, 0xfedcba98};
    const n2t_draw_line line = {-1.5f, 2.25f, 22.5f, -7, 1.25f, 0xaabbccdd};
    n2t_draw_cell_grid_delta grid = {17, -8, 9, 18, {records, used}};
    static const char utf8[] = "café 世界 🌍";
    const n2t_draw_text_run text = {5.5f, -3.25f, 77, 12.5f, 0xffabcdef,
                                    {utf8, sizeof utf8 - 1}};
    const n2t_draw_blit_surface blit = {123, 4, 5, -12, 16, 320, 240};
    const n2t_draw_clip_pop pop = {0};
    n2t_draw_builder b;
    n2t_bytes payload;
    CHECK(n2t_draw_builder_init(&b) == 0);
    CHECK(n2t_draw_builder_clip_pop(&b, &pop) == -EINVAL);
    CHECK(n2t_draw_builder_clear(&b, &clear) == 0);
    CHECK(n2t_draw_builder_clip_push(&b, &clip) == 0);
    CHECK(n2t_draw_builder_finish(&b, &payload) == -EINVAL);
    CHECK(n2t_draw_builder_fill_rect(&b, &fill) == 0);
    CHECK(n2t_draw_builder_rounded_rect(&b, &round) == 0);
    CHECK(n2t_draw_builder_line(&b, &line) == 0);
    CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) == 0);
    CHECK(n2t_draw_builder_text_run(&b, &text) == 0);
    CHECK(n2t_draw_builder_blit_surface(&b, &blit) == 0);
    CHECK(n2t_draw_builder_clip_pop(&b, &pop) == 0);
    CHECK(n2t_draw_builder_finish(&b, &payload) == 0);

    n2t_draw_iter it;
    n2t_draw_command cmd;
    CHECK(n2t_draw_iter_init(&it, payload.data, payload.len - 1) < 0);
    CHECK(n2t_draw_iter_init(&it, payload.data, payload.len) == 0);
    CHECK(next_draw(&it, N2T_DRAW_CLEAR, 4).body.clear.color == clear.color);
    n2t_draw_clip_push p = next_draw(&it, N2T_DRAW_CLIP_PUSH, 16).body.clip_push;
    CHECK(p.x == clip.x && p.y == clip.y && p.w == clip.w && p.h == clip.h);
    n2t_draw_fill_rect f = next_draw(&it, N2T_DRAW_FILL_RECT, 20).body.fill_rect;
    CHECK(f.x == fill.x && f.y == fill.y && f.w == fill.w && f.h == fill.h);
    CHECK(f.color == fill.color);
    n2t_draw_rounded_rect r = next_draw(&it, N2T_DRAW_ROUNDED_RECT, 24).body.rounded_rect;
    CHECK(r.x == round.x && r.y == round.y && r.w == round.w && r.h == round.h);
    CHECK(r.color == round.color && r.radius == round.radius);
    n2t_draw_line l = next_draw(&it, N2T_DRAW_LINE, 24).body.line;
    CHECK(l.x1 == line.x1 && l.y1 == line.y1 && l.x2 == line.x2 && l.y2 == line.y2);
    CHECK(l.width == line.width && l.color == line.color);
    cmd = next_draw(&it, N2T_DRAW_CELL_GRID_DELTA, 16 + used);
    n2t_draw_cell_grid_delta g = cmd.body.cell_grid_delta;
    CHECK(g.x == grid.x && g.y == grid.y && g.cell_w == grid.cell_w && g.cell_h == grid.cell_h);
    CHECK(g.cells.len == used && !memcmp(g.cells.data, records, used));
    cmd = next_draw(&it, N2T_DRAW_TEXT_RUN, 24 + text.text.len);
    n2t_draw_text_run t = cmd.body.text_run;
    CHECK(t.x == text.x && t.y == text.y && t.font_id == text.font_id);
    CHECK(t.size == text.size && t.color == text.color);
    CHECK(t.text.len == text.text.len && !memcmp(t.text.data, utf8, t.text.len));
    n2t_draw_blit_surface s = next_draw(&it, N2T_DRAW_BLIT_SURFACE, 28).body.blit_surface;
    CHECK(s.source_id == blit.source_id && s.src_x == blit.src_x && s.src_y == blit.src_y);
    CHECK(s.x == blit.x && s.y == blit.y && s.w == blit.w && s.h == blit.h);
    next_draw(&it, N2T_DRAW_CLIP_POP, 0);
    CHECK(n2t_draw_iter_next(&it, &cmd) == 0);

    CHECK(n2t_draw_builder_clip_push(&b, &clip) == 0);
    uint8_t *storage = b.buf.data;
    n2t_draw_builder_reset(&b);
    CHECK(b.buf.data == storage);
    grid.cells.len--;
    CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) < 0);
    CHECK(n2t_draw_builder_clear(&b, &clear) == 0);
    CHECK(n2t_draw_builder_finish(&b, &payload) == 0);
    CHECK(n2t_draw_iter_init(&it, payload.data, payload.len) == 0);
    CHECK(next_draw(&it, N2T_DRAW_CLEAR, 4).body.clear.color == clear.color);
    CHECK(n2t_draw_iter_next(&it, &cmd) == 0);
    n2t_draw_builder_free(&b);
}

static void test_draw_errors(void)
{
    n2t_draw_iter it;
    n2t_draw_command cmd;
    uint8_t wire[64] = {0};
    n2t_bytes commands = {wire, N2T_DRAW_HEADER_SIZE};
    wire[0] = 0xff;
    CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
    CHECK(n2t_draw_iter_next(&it, &cmd) == -EINVAL);
    wire[0] = N2T_DRAW_CLIP_POP;
    CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
    CHECK(n2t_draw_iter_next(&it, &cmd) == -EINVAL);
    wire[0] = N2T_DRAW_CLEAR;
    wire[2] = 4;
    for (commands.len = 1; commands.len < N2T_DRAW_HEADER_SIZE + 4; ++commands.len) {
        CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
        CHECK(n2t_draw_iter_next(&it, &cmd) < 0);
    }
    n2t_draw_builder b;
    CHECK(n2t_draw_builder_init(&b) == 0);
    n2t_bytes empty;
    CHECK(n2t_draw_builder_finish(&b, &empty) == 0 && empty.len == 4);
    CHECK(n2t_draw_iter_init(&it, empty.data, empty.len) == 0);
    CHECK(n2t_draw_iter_next(&it, &cmd) == 0);
    CHECK(n2t_draw_iter_init(&it, wire, N2T_MAX_PAYLOAD_LEN + 1) == -EMSGSIZE);
    commands.len = N2T_MAX_PAYLOAD_LEN - 3;
    CHECK(n2t_draw_iter_init_commands(&it, commands) == -EMSGSIZE);

#define CHECK_DRAW(name, expected, ...) do {                                    \
    n2t_draw_##name value = {__VA_ARGS__};                                     \
    CHECK(n2t_draw_builder_##name(&b, &value) == (expected));                   \
    int size = n2t_encode_draw_##name(wire, sizeof wire, &value);               \
    CHECK(size > 0);                                                           \
    CHECK(!n2t_draw_iter_init_commands(&it, (n2t_bytes){wire, size}));          \
    CHECK(n2t_draw_iter_next(&it, &cmd) == ((expected) ? (expected) : 1));      \
} while (0)
    CHECK_DRAW(line, 0, .width = 0);
    CHECK_DRAW(line, -EINVAL, .width = -0.5f);
    CHECK_DRAW(line, -EINVAL, .width = NAN);
    CHECK_DRAW(line, -EINVAL, .x1 = INFINITY);
    CHECK_DRAW(line, -EINVAL, .y1 = NAN);
    CHECK_DRAW(line, -EINVAL, .x2 = -INFINITY);
    CHECK_DRAW(line, -EINVAL, .y2 = NAN);
    CHECK_DRAW(rounded_rect, -EINVAL, .radius = INFINITY);
    CHECK_DRAW(text_run, 0, .size = 0);
    CHECK_DRAW(text_run, 0, .size = 256);
    CHECK_DRAW(text_run, -EINVAL, .size = 256.5f);
    CHECK_DRAW(text_run, -EINVAL, .size = NAN);
    CHECK_DRAW(text_run, -EINVAL, .x = INFINITY);
    CHECK_DRAW(text_run, -EINVAL, .y = NAN);
#undef CHECK_DRAW
    n2t_draw_builder_reset(&b);

    int n = n2t_encode_draw_clip_push(wire, sizeof wire, &(n2t_draw_clip_push){0});
    CHECK(n > 0);
    commands.len = n;
    CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
    next_draw(&it, N2T_DRAW_CLIP_PUSH, 16);
    CHECK(n2t_draw_iter_next(&it, &cmd) == -EINVAL);

    const n2t_draw_clip_push clip = {0};
    for (unsigned i = 0; i < 256; ++i)
        CHECK(!n2t_draw_builder_clip_push(&b, &clip));
    CHECK(n2t_draw_builder_clip_push(&b, &clip) == -E2BIG);
    CHECK(!n2t_buf_write(&b.buf, wire, n));
    CHECK(!n2t_draw_iter_init_commands(&it, (n2t_bytes){b.buf.data + 4, b.buf.len - 4}));
    for (unsigned i = 0; i < 256; ++i)
        next_draw(&it, N2T_DRAW_CLIP_PUSH, 16);
    CHECK(n2t_draw_iter_next(&it, &cmd) == -E2BIG && it.depth == 256);
    n2t_draw_builder_reset(&b);

    uint8_t record[40];
    n2t_cell cell = {.grapheme = {"A", 1}};
    int bytes = n2t_encode_cell(record, sizeof record, &cell);
    CHECK(bytes == 19);
    /* Pin check_cells' wire assumptions against the generated codec. */
    memset(record, 0xff, 14); /* All fixed fields are unrestricted. */
    CHECK(!memcmp(record + 14, (uint8_t[]){1, 0, 0, 0, 'A'}, 5));
    n2t_cell decoded;
    CHECK(n2t_decode_cell(&decoded, record, bytes) == bytes);
    CHECK(decoded.grapheme.data == (const char *)record + 18 && decoded.grapheme.len == 1);
    n2t_draw_cell_grid_delta grid = {.cells = {NULL, bytes}};
    CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) == -EINVAL);
    grid.cells.data = record;
    CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) == 0);
    n2t_draw_builder_reset(&b);
    record[17] = 1; /* High byte of the little-endian grapheme length. */
    CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) == -EMSGSIZE);
    record[17] = 0;
    /* Match the generated decoder at every truncation boundary. */
    for (int len = 1; len < bytes; ++len) {
        grid.cells.len = len;
        CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) ==
              n2t_decode_cell(&decoded, record, len));
    }
    /* Keep the outer length correct while the nested string lacks its byte. */
    grid.cells.len = bytes - 1;
    for (int i = 0; i < 2; ++i) {
        if (i) {
            grid.cells.len = bytes;
            record[bytes - 1] = 0xff;
        }
        CHECK(n2t_draw_builder_cell_grid_delta(&b, &grid) < 0);
        n = n2t_encode_draw_cell_grid_delta(wire, sizeof wire, &grid);
        CHECK(n > 0);
        commands.len = n;
        CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
        CHECK(n2t_draw_iter_next(&it, &cmd) < 0);
    }

    const n2t_string invalid[] = {
        {"\xed\xa0\x80", 3}, {"\xe0\x80\xaf", 3}, {"\xf0\x9f\x8c", 3}
    };
    n2t_draw_text_run t = {0};
    for (size_t i = 0; i < COUNT(invalid); ++i) {
        t.text = invalid[i];
        CHECK(n2t_draw_builder_text_run(&b, &t) == -EINVAL);
        n = n2t_encode_draw_text_run(wire, sizeof wire, &t);
        CHECK(n > 0);
        commands.len = n;
        CHECK(n2t_draw_iter_init_commands(&it, commands) == 0);
        CHECK(n2t_draw_iter_next(&it, &cmd) == -EINVAL);
    }

    /* Fill exactly the payload cap including list prefix and text metadata. */
    char *large = malloc(N2T_MAX_PAYLOAD_LEN);
    CHECK(large);
    memset(large, 'x', N2T_MAX_PAYLOAD_LEN);
    t.text = (n2t_string){large, N2T_MAX_PAYLOAD_LEN};
    CHECK(n2t_draw_builder_text_run(&b, &t) == -EMSGSIZE);
    t.text.len -= 4 + N2T_DRAW_HEADER_SIZE + 24;
    CHECK(n2t_draw_builder_text_run(&b, &t) == 0);
    free(large);
    CHECK(n2t_draw_builder_clear(&b, &(n2t_draw_clear){0}) == -EMSGSIZE);
    n2t_bytes payload;
    CHECK(n2t_draw_builder_finish(&b, &payload) == 0);
    CHECK(payload.len == N2T_MAX_PAYLOAD_LEN);
    n2t_draw_builder_free(&b);
}

enum { TILE_SIZE = 128 * 128 * 4 };

typedef int (*codec_fn)(void *, size_t, const void *, size_t);

static void check_tile(const uint8_t *pixels, size_t len, int compressible)
{
    static const struct {
        uint16_t flag;
        codec_fn encode, decode;
        int short_error;
    } modes[] = {
        {0, NULL, NULL, -ENOBUFS},
        {N2T_FLAG_COMPRESSED_LZ4, n2t_compress_lz4, n2t_decompress_lz4, -EINVAL},
        {N2T_FLAG_COMPRESSED_ZSTD, n2t_compress_zstd, n2t_decompress_zstd, -EMSGSIZE}
    };
    uint8_t packed[TILE_SIZE * 2], out[TILE_SIZE];
    const size_t over = N2T_MAX_PAYLOAD_LEN + 1;
    for (size_t i = 0; i < COUNT(modes); ++i) {
        uint16_t flags = modes[i].flag;
        codec_fn encode = modes[i].encode, decode = modes[i].decode;
        uint8_t *dst = len ? out : NULL;
        if (encode) {
            int n = encode(packed, sizeof packed, pixels, len);
            CHECK(n > 0);
            if (compressible) CHECK((size_t)n < len);
            memset(out, 0, sizeof out);
            CHECK(decode(dst, len, packed, n) == (int)len);
            CHECK(!len || !memcmp(out, pixels, len));
            CHECK(decode(out, over, packed, n) == -EMSGSIZE);
            CHECK(decode(dst, len, packed, n - 1) == -EINVAL);
            if (len) {
                CHECK(decode(out, 32, packed, n) == modes[i].short_error);
                CHECK(encode(packed, 1, pixels, len) == -ENOBUFS);
            }
        }
        int n = n2t_raster_compress(flags, packed, sizeof packed, pixels, len);
        CHECK(n >= 0);
        if (!flags) {
            CHECK(n == (int)len && (!len || !memcmp(packed, pixels, len)));
        } else {
            CHECK(n > 0);
            memset(out, 0, sizeof out);
            CHECK(decode(dst, len, packed, n) == (int)len);
            CHECK(!len || !memcmp(out, pixels, len));
        }
        memset(out, 0, sizeof out);
        CHECK(n2t_raster_decompress(flags, dst, len, packed, n) == (int)len);
        CHECK(!len || !memcmp(out, pixels, len));
        CHECK(n2t_raster_decompress(flags, out, over, packed, n) == -EMSGSIZE);
        if (len) {
            CHECK(n2t_raster_decompress(flags, out, len - 1, packed, n) == modes[i].short_error);
            CHECK(n2t_raster_compress(flags, packed, 1, pixels, len) == -ENOBUFS);
        }
    }
}

static void test_codec_limits(void)
{
    uint8_t src[128] = {1}, packed[256], out[sizeof src];
    const size_t over = (size_t)INT_MAX + 1;
    CHECK(n2t_compress_lz4(packed, sizeof packed, NULL, over) == -EMSGSIZE);
    CHECK(n2t_decompress_lz4(out, sizeof out, NULL, over) == -EMSGSIZE);
    CHECK(n2t_compress_lz4(NULL, over, src, sizeof src) == -EMSGSIZE);
    CHECK(n2t_decompress_lz4(NULL, over, src, sizeof src) == -EMSGSIZE);
    CHECK(n2t_raster_compress(N2T_FLAG_COMPRESSED_LZ4, NULL, over,
                              src, sizeof src) == -EMSGSIZE);

    int n = n2t_compress_zstd(packed, sizeof packed, src, sizeof src);
    CHECK(n > 1);
    /* Even a truncated body must fail the declared-size check first. */
    CHECK(ZSTD_getFrameContentSize(packed, n - 1) == sizeof src);
    CHECK(n2t_decompress_zstd(out, sizeof out - 1, packed, n - 1) == -EMSGSIZE);

    ZSTD_CCtx *ctx = ZSTD_createCCtx();
    CHECK(ctx);
    ZSTD_inBuffer input = {src, sizeof src, 0};
    ZSTD_outBuffer output = {packed, sizeof packed, 0};
    CHECK(!ZSTD_isError(ZSTD_compressStream2(ctx, &output, &input, ZSTD_e_continue)));
    CHECK(input.pos == input.size);
    CHECK(ZSTD_compressStream2(ctx, &output, &input, ZSTD_e_end) == 0);
    ZSTD_freeCCtx(ctx);
    CHECK(ZSTD_getFrameContentSize(packed, output.pos) == ZSTD_CONTENTSIZE_UNKNOWN);
    CHECK(n2t_decompress_zstd(out, sizeof out, packed, output.pos) == (int)sizeof src);
    CHECK(!memcmp(out, src, sizeof src));
    CHECK(n2t_decompress_zstd(out, sizeof out - 1, packed, output.pos) == -ENOBUFS);
}

static void test_compression(void)
{
    uint8_t pixels[TILE_SIZE];
    check_tile(NULL, 0, 0);
    memset(pixels, 0xff, sizeof pixels);
    check_tile(pixels, sizeof pixels, 1);
    for (size_t i = 0; i < sizeof pixels; i += 4) {
        uint8_t x = (uint8_t)((i / 4) % 128);
        pixels[i] = x;
        pixels[i + 1] = 255 - x;
        pixels[i + 2] = 2 * x;
        pixels[i + 3] = 255;
    }
    check_tile(pixels, sizeof pixels, 1);
    uint32_t state = 0x12345678;
    for (size_t i = 0; i < sizeof pixels; ++i) {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        pixels[i] = (uint8_t)state;
    }
    check_tile(pixels, sizeof pixels, 0);
    uint8_t dst[64];
    CHECK(n2t_raster_compress(BOTH, dst, sizeof dst, pixels, 8) == -EINVAL);
    CHECK(n2t_raster_decompress(BOTH, dst, sizeof dst, pixels, 8) == -EINVAL);
}

int main(void)
{
    test_ring();
    test_short_writes();
    test_frames();
    test_large_frame();
    test_header_rules();
    test_frame_errors();
    test_draw();
    test_draw_errors();
    test_codec_limits();
    test_compression();
    puts("ring, frame, draw, compression: PASS");
    return 0;
}
