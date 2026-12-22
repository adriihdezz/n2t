/* Standalone integration test. Link like test_scene_session with server core and libn2t. */
#include "n2t_client.h"
#include "n2t_compress.h"
#include "n2t_server.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #expr); \
        exit(EXIT_FAILURE); \
    } \
} while (0)

enum { W = 256, ROWS = 64, BLOCK = W * ROWS * 4, LIMIT = BLOCK + 26, Z = N2T_FLAG_COMPRESSED_ZSTD };

static void *serve(void *server)
{
    CHECK(n2t_server_run(server) == 0);
    return NULL;
}

static n2t_client *peer(n2t_server *server, bool local)
{
    n2t_transport *a, *b;
    if (local) {
        CHECK(n2t_transport_socketpair(&a, &b) == 0);
    } else {
        int up[2], down[2];
        CHECK(pipe(up) == 0 && pipe(down) == 0);
        a = n2t_transport_stdio_open(up[0], down[1]);
        b = n2t_transport_stdio_open(down[0], up[1]);
    }
    CHECK(a && b && n2t_server_add_client(server, a, N2T_CONN_RAW) == 0);
    n2t_client *c = n2t_client_from_transport(b);
    CHECK(c);
    return c;
}

static int receive(n2t_client *c, uint16_t op, uint32_t id, uint16_t flags, const uint8_t **data)
{
    n2t_header h;
    size_t len;
    int fd;
    CHECK(n2t_client_step(c, 3000) == 1);
    CHECK(n2t_client_poll_frame(c, &h, data, &len, &fd) == 1);
    CHECK(h.opcode == op && h.target_id == id && h.flags == flags);
    CHECK(fd == -1 && len == h.payload_len && len <= LIMIT);
    return len;
}

static void barrier(n2t_client *c)
{
    const uint8_t *data;
    CHECK(n2t_client_session_list(c) == 0);
    receive(c, N2T_OP_SESSION_LIST_REPLY, 0, 0, &data);
}

static void expect_tile(n2t_client *c, uint32_t id, n2t_raster_tile expected, uint16_t flags)
{
    const uint8_t *data;
    int len = receive(c, N2T_OP_RASTER_TILE, id, flags, &data);
    n2t_raster_tile t;
    CHECK(n2t_decode_raster_tile(&t, data, len) == len);
    CHECK(t.x == expected.x && t.y == expected.y && t.w == expected.w && t.h == expected.h);
    CHECK(t.format == N2T_PIXEL_FORMAT_RGBA8 && t.stride == t.w * 4);
    uint8_t pixels[BLOCK];
    int raw = t.stride * t.h;
    CHECK(raw == (int)expected.pixels.len && raw <= BLOCK);
    CHECK(flags ? t.pixels.len <= (unsigned)raw * 7 / 8 : t.pixels.len == (unsigned)raw);
    CHECK(n2t_raster_decompress(flags, pixels, raw, t.pixels.data, t.pixels.len) == raw);
    CHECK(!memcmp(pixels, expected.pixels.data, raw));
}

static void acknowledge(n2t_client *c, uint32_t id, uint64_t seq)
{
    const uint8_t *data;
    int len = receive(c, N2T_OP_FRAME_COMMIT, id, N2T_FLAG_END_OF_FRAME, &data);
    n2t_frame_commit m;
    CHECK(n2t_decode_frame_commit(&m, data, len) == len && m.sequence == seq);
    CHECK(n2t_client_frame_ack(c, id, seq, 1) == 0);
    barrier(c);
}

static void run(bool local, uint64_t viewer_caps, bool use, bool opaque)
{
    n2t_server_config cfg = {.max_clients = 2, .max_surfaces = 1, .max_payload_len = LIMIT};
    n2t_server *s = n2t_server_create(&cfg);
    CHECK(s);
    n2t_client *owner = peer(s, false), *viewer = peer(s, local);
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, serve, s) == 0);
    uint64_t caps = N2T_CAP_RASTER_TILE | N2T_CAP_LZ4;
    CHECK(n2t_client_handshake(owner, N2T_CLIENT_ROLE_PLUGIN, caps, "p") == 0);
    caps |= viewer_caps;
    CHECK(n2t_client_handshake(viewer, N2T_CLIENT_ROLE_VIEWER, caps, "v") == 0);
    CHECK(n2t_client_get_info(viewer)->caps == caps);
    CHECK(n2t_client_session_create(owner, "r") == 0);
    const uint8_t *data;
    n2t_session_create session;
    int len = receive(owner, N2T_OP_SESSION_CREATE, 0, 0, &data);
    CHECK(n2t_decode_session_create(&session, data, len) == len);
    uint32_t room = session.session_id;
    int blocks = opaque ? 4 : use ? 34 : 1;
    CHECK(n2t_client_surface_create(owner, room, W, blocks * ROWS, 1) == 0);
    n2t_surface_create surface;
    len = receive(owner, N2T_OP_SURFACE_CREATE, room, 0, &data);
    CHECK(n2t_decode_surface_create(&surface, data, len) == len);
    uint32_t id = surface.surface_id;
    CHECK(n2t_client_session_attach(viewer, room, false) == 0);
    receive(viewer, N2T_OP_SURFACE_CONFIGURE, id, 0, &data);
    receive(viewer, N2T_OP_SURFACE_TITLE, id, 0, &data);

    /* Leave the viewer unread across a producer barrier. 17 noisy tiles
     * exceed the output high-water mark, followed by 17 compressible ones. */
    uint8_t noise[BLOCK], pattern[BLOCK];
    uint32_t state = 1;
    for (unsigned i = 0; i < BLOCK; ++i) {
        state = state * 1664525u + 1013904223u;
        noise[i] = state >> 24;
        pattern[i] = i / 128;
    }
    uint8_t translucent[BLOCK], expected_rgb[BLOCK / 4 * 3];
    if (opaque) {
        for (unsigned i = 0; i < BLOCK; i += 4)
            noise[i + 3] = pattern[i + 3] = 255;
        memcpy(translucent, noise, BLOCK);
        translucent[BLOCK - 1] = 254;
    }
    n2t_raster_tile tile = {0, 0, W, ROWS, N2T_PIXEL_FORMAT_RGBA8, W * 4, {pattern, BLOCK}};
    for (int i = 0; i < blocks; ++i) {
        tile.y = i * ROWS;
        tile.pixels.data = opaque && i == 1 ? translucent : i < blocks / 2 ? noise : pattern;
        CHECK(n2t_client_send_raster_tile(owner, id, &tile, 0) == 0);
        CHECK(n2t_client_flush(owner, 3000) == 0);
    }
    CHECK(n2t_client_frame_commit(owner, id, 1) == 0);
    barrier(owner);
    for (int i = 0; i < blocks; ++i) {
        tile.y = i * ROWS;
        tile.pixels.data = opaque && i == 1 ? translucent : i < blocks / 2 ? noise : pattern;
        bool expect_rgb = opaque && (caps & N2T_CAP_RGB8_REPLAY) && i != 1 && (!use || !i);
        if (expect_rgb) {
            len = receive(viewer, N2T_OP_RASTER_TILE, id, 0, &data);
            n2t_raster_tile t;
            CHECK(n2t_decode_raster_tile(&t, data, len) == len);
            CHECK(t.format == N2T_PIXEL_FORMAT_RGB8 && t.stride == W * 3);
            CHECK(!t.x && t.y == i * ROWS && t.w == W && t.h == ROWS);
            for (unsigned j = 0; j < BLOCK / 4; ++j)
                memcpy(expected_rgb + 3 * j, tile.pixels.data + 4 * j, 3);
            CHECK(t.pixels.len == sizeof expected_rgb &&
                  !memcmp(t.pixels.data, expected_rgb, sizeof expected_rgb));
        } else {
            expect_tile(viewer, id, tile, use && (opaque || i >= blocks / 2) ? Z : 0);
        }
    }
    acknowledge(viewer, id, 1);

    /* An ACK permits sparse, strided deltas straddling the size threshold. */
    n2t_raster_tile a = {1, 1, 32, 32, N2T_PIXEL_FORMAT_RGBA8, 128, {pattern, 4096}};
    n2t_raster_tile b = {200, 1, 31, 32, N2T_PIXEL_FORMAT_RGBA8, 124, {pattern, 3968}};
    CHECK(n2t_client_send_raster_tile(owner, id, &a, 0) == 0);
    CHECK(n2t_client_send_raster_tile(owner, id, &b, 0) == 0);
    CHECK(n2t_client_frame_commit(owner, id, 2) == 0);
    barrier(owner);
    expect_tile(viewer, id, a, use ? Z : 0);
    expect_tile(viewer, id, b, 0);
    acknowledge(viewer, id, 2);
    if (opaque) {
        tile.y = ROWS * 2;
        tile.pixels.data = noise;
        CHECK(n2t_client_send_raster_tile(owner, id, &tile, 0) == 0);
        CHECK(n2t_client_frame_commit(owner, id, 3) == 0);
        barrier(owner);
        expect_tile(viewer, id, tile, use ? Z : 0);
        acknowledge(viewer, id, 3);
    }
    n2t_server_stop(s);
    CHECK(pthread_join(thread, NULL) == 0);
    n2t_server_destroy(s);
    n2t_client_destroy(viewer);
    n2t_client_destroy(owner);
}

static void run_small_rgb8(enum n2t_client_role role, uint64_t viewer_caps,
                           uint32_t w, uint32_t h, bool opaque)
{
    n2t_server_config cfg = {.max_clients = 2, .max_surfaces = 1, .max_payload_len = LIMIT};
    n2t_server *s = n2t_server_create(&cfg);
    CHECK(s);
    n2t_client *owner = peer(s, false), *viewer = peer(s, true);
    pthread_t thread;
    CHECK(pthread_create(&thread, NULL, serve, s) == 0);
    uint64_t caps = N2T_CAP_RASTER_TILE;
    CHECK(n2t_client_handshake(owner, N2T_CLIENT_ROLE_PLUGIN, caps, "p") == 0);
    caps |= viewer_caps;
    CHECK(n2t_client_handshake(viewer, role, caps, "v") == 0);
    CHECK(n2t_client_get_info(viewer)->caps == caps);
    CHECK(n2t_client_session_create(owner, "r") == 0);
    const uint8_t *data;
    n2t_session_create session;
    int len = receive(owner, N2T_OP_SESSION_CREATE, 0, 0, &data);
    CHECK(n2t_decode_session_create(&session, data, len) == len);
    uint32_t room = session.session_id;
    CHECK(n2t_client_surface_create(owner, room, w, h, 1) == 0);
    n2t_surface_create surface;
    len = receive(owner, N2T_OP_SURFACE_CREATE, room, 0, &data);
    CHECK(n2t_decode_surface_create(&surface, data, len) == len);
    uint32_t id = surface.surface_id;
    CHECK(n2t_client_session_attach(viewer, room, role == N2T_CLIENT_ROLE_SPECTATOR) == 0);
    receive(viewer, N2T_OP_SURFACE_CONFIGURE, id, 0, &data);
    receive(viewer, N2T_OP_SURFACE_TITLE, id, 0, &data);

    uint32_t raw = w * h * 4, rgb_len = w * h * 3;
    uint8_t rgba[4096], rgb[3072];
    CHECK(raw < 4096);
    uint32_t state = 7;
    for (uint32_t i = 0; i < raw; i += 4) {
        state = state * 1664525u + 1013904223u;
        rgba[i] = state >> 24;
        rgba[i + 1] = (state >> 16) & 255;
        rgba[i + 2] = (state >> 8) & 255;
        rgba[i + 3] = 255;
        memcpy(rgb + i / 4 * 3, rgba + i, 3);
    }
    if (!opaque)
        rgba[raw - 1] = 254;
    n2t_raster_tile tile = {0, 0, w, h, N2T_PIXEL_FORMAT_RGBA8, w * 4, {rgba, raw}};
    CHECK(n2t_client_send_raster_tile(owner, id, &tile, 0) == 0);
    CHECK(n2t_client_frame_commit(owner, id, 1) == 0);
    barrier(owner);

    len = receive(viewer, N2T_OP_RASTER_TILE, id, 0, &data);
    n2t_raster_tile t;
    CHECK(n2t_decode_raster_tile(&t, data, len) == len);
    CHECK(!t.x && !t.y && t.w == w && t.h == h);
    if (opaque) {
        CHECK(t.format == N2T_PIXEL_FORMAT_RGB8 && t.stride == w * 3);
        CHECK(t.pixels.len == rgb_len && !memcmp(t.pixels.data, rgb, rgb_len));
    } else {
        CHECK(t.format == N2T_PIXEL_FORMAT_RGBA8 && t.stride == w * 4);
        CHECK(t.pixels.len == raw && !memcmp(t.pixels.data, rgba, raw));
    }
    acknowledge(viewer, id, 1);

    /* Damage against an acknowledged base stays RGBA8 even when opaque. */
    rgba[0] ^= 1;
    CHECK(n2t_client_send_raster_tile(owner, id, &tile, 0) == 0);
    CHECK(n2t_client_frame_commit(owner, id, 2) == 0);
    barrier(owner);
    expect_tile(viewer, id, tile, 0);
    acknowledge(viewer, id, 2);

    n2t_server_stop(s);
    CHECK(pthread_join(thread, NULL) == 0);
    n2t_server_destroy(s);
    n2t_client_destroy(viewer);
    n2t_client_destroy(owner);
}

int main(void)
{
    run(false, N2T_CAP_ZSTD, true, false);
    run(false, 0, false, false);
    run(true, 0, false, false);
    run(true, N2T_CAP_ZSTD, false, false);
    run(true, N2T_CAP_REMOTE_REPLAY, false, false);
    run(true, N2T_CAP_REMOTE_REPLAY | N2T_CAP_ZSTD, true, false);
    uint64_t remote = N2T_CAP_REMOTE_REPLAY | N2T_CAP_ZSTD;
    run(true, remote, true, true);
    run(true, remote | N2T_CAP_RGB8_REPLAY, true, true);
    run(true, N2T_CAP_REMOTE_REPLAY | N2T_CAP_RGB8_REPLAY, false, true);
    run_small_rgb8(N2T_CLIENT_ROLE_VIEWER, N2T_CAP_REMOTE_REPLAY | N2T_CAP_RGB8_REPLAY, 1, 1, true);
    run_small_rgb8(N2T_CLIENT_ROLE_VIEWER, N2T_CAP_REMOTE_REPLAY | N2T_CAP_RGB8_REPLAY, 1, 1, false);
    run_small_rgb8(N2T_CLIENT_ROLE_VIEWER, remote | N2T_CAP_RGB8_REPLAY, 31, 32, true);
    run_small_rgb8(N2T_CLIENT_ROLE_SPECTATOR, N2T_CAP_REMOTE_REPLAY | N2T_CAP_RGB8_REPLAY, 31, 32, true);
    puts("PASS adaptive Zstd raster replay");
}
