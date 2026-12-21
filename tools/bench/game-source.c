// Single-surface writer for a fresh remote-game.py host on the encoder machine.
#include "game-source.h"
#include "game-scene.h"
#include "n2t_client.h"
#define n2t_shm_attach map_buffer
#include "n2t_shm.h"
#undef n2t_shm_attach
extern int map_buffer(int, size_t, int, n2t_shm *) __asm__("n2t_shm_attach");
#include <string.h>

static n2t_client *client;
static uint32_t surface;
static unsigned last_key;

static void expect(bool ok, const char *what)
{
    if (!ok) {
        fprintf(stderr, "n2t game source: %s\n", what);
        exit(1);
    }
}

void source_open(const char *socket)
{
    client = n2t_client_connect_unix(socket);
    uint64_t caps = N2T_CAP_RASTER_TILE | N2T_CAP_SHM | N2T_CAP_SHM_REPLAY;
    expect(client && !n2t_client_handshake(client, N2T_CLIENT_ROLE_VIEWER, caps, "video") &&
           (n2t_client_get_info(client)->caps & N2T_CAP_SHM_REPLAY), "SHM replay unavailable");
    n2t_header h;
    const uint8_t *p;
    size_t len;
    int fd;
    n2t_session_list_reply list;
    n2t_session_info info;
    expect(!n2t_client_session_list(client) && n2t_client_step(client, 3000) == 1 &&
           n2t_client_poll_frame(client, &h, &p, &len, &fd) == 1 && fd < 0 &&
           h.opcode == N2T_OP_SESSION_LIST_REPLY && !h.target_id &&
           n2t_decode_session_list_reply(&list, p, len) == (int)len &&
           n2t_decode_session_info(&info, list.sessions.data, list.sessions.len) == (int)list.sessions.len &&
           info.session_id && info.clients == 1 && info.name.len == 7 &&
           !memcmp(info.name.data, "Wayland", 7), "expected a private Wayland session");
    expect(!n2t_client_session_attach(client, info.session_id, false), "session attach failed");
}

void source_key(unsigned key)
{
    expect(surface && key == last_key + 1 && key <= 20, "invalid input");
    n2t_key_event event = {SDL_SCANCODE_A + key - 1, 0, N2T_KEY_ACTION_PRESS};
    expect(!n2t_client_send_key(client, surface, &event), "key press failed");
    event.action = N2T_KEY_ACTION_RELEASE;
    expect(!n2t_client_send_key(client, surface, &event) && !n2t_client_flush(client, 1000),
           "key release failed");
    last_key = key;
}

static unsigned marker(const uint8_t *rgba)
{
    const uint8_t *top = rgba + 4 * (W * (H / 4) + W / 2);
    const uint8_t *bottom = top + 4 * W * (H / 2);
    for (int i = 0; i < 3; i++)
        if (top[i] + bottom[i] != 255) return 0;
    unsigned tick = top[1] * 256u + top[2];
    expect(tick && top[0] <= last_key, "unexpected game marker");
    return (tick << 5) | top[0];
}

unsigned source_frame(SDL_Surface *screen)
{
    static unsigned previous;
    Uint64 deadline = SDL_GetTicks() + 3000;
    n2t_shm snapshot = {0};
    n2t_shm_attach attach;
    uint64_t sequence = 0;
    for (;;) {
        n2t_header h;
        const uint8_t *p;
        size_t len;
        int fd;
        Uint64 now = SDL_GetTicks();
        expect(now < deadline && n2t_client_step(client, (int)(deadline - now)) == 1 &&
               n2t_client_poll_frame(client, &h, &p, &len, &fd) == 1, "frame timeout or disconnect");
        expect(h.target_id && (!surface || h.target_id == surface), "unexpected surface");
        if (h.opcode == N2T_OP_SURFACE_CONFIGURE && !snapshot.size) {
            n2t_surface_configure m;
            expect(fd < 0 && n2t_decode_surface_configure(&m, p, len) == (int)len &&
                   m.width == W && m.height == H && m.scale == 1, "unexpected geometry");
            if (!surface) {
                surface = h.target_id;
                expect(!n2t_client_send_focus(client, surface, true), "focus failed");
            }
        } else if (h.opcode == N2T_OP_SURFACE_TITLE && !snapshot.size && fd < 0) {
            continue;
        } else if (h.opcode == N2T_OP_SHM_ATTACH && surface && !snapshot.size) {
            expect(fd >= 0 && n2t_decode_shm_attach(&attach, p, len) == (int)len &&
                   attach.buffer_id && !attach.offset && attach.width == W && attach.height == H &&
                   attach.format == N2T_PIXEL_FORMAT_RGBA8 && attach.stride == W * 4 &&
                   attach.size == W * H * 4 && !n2t_shm_check_snapshot(fd, attach.size) &&
                   !map_buffer(fd, attach.size, 0, &snapshot), "invalid snapshot");
        } else if (h.opcode == N2T_OP_SHM_DAMAGE && snapshot.size && !sequence) {
            n2t_shm_damage d;
            expect(fd < 0 && n2t_decode_shm_damage(&d, p, len) == (int)len &&
                   d.buffer_id == attach.buffer_id && d.sequence && !d.x && !d.y &&
                   d.w == W && d.h == H, "expected full game damage");
            sequence = d.sequence;
        } else if (h.opcode == N2T_OP_FRAME_COMMIT && sequence) {
            n2t_frame_commit m;
            expect(fd < 0 && n2t_decode_frame_commit(&m, p, len) == (int)len &&
                   m.sequence == sequence, "snapshot sequence mismatch");
            unsigned code = marker(snapshot.data);
            unsigned tick = code >> 5;
            expect(tick >= previous, "game marker disappeared or regressed");
            if (tick > previous)
                check(SDL_ConvertPixels(W, H, SDL_PIXELFORMAT_RGBA32, snapshot.data, W * 4,
                                        screen->format, screen->pixels, screen->pitch));
            n2t_shm_destroy(&snapshot);
            expect(!n2t_client_send_shm_release(client, surface, attach.buffer_id) &&
                   !n2t_client_frame_ack(client, surface, sequence, 1) &&
                   !n2t_client_flush(client, 1000), "snapshot release failed");
            sequence = 0;
            if (tick > previous) {
                previous = tick;
                return code;
            }
        } else {
            fprintf(stderr, "n2t game source: unexpected %s\n", n2t_opcode_name(h.opcode));
            exit(1);
        }
    }
}
