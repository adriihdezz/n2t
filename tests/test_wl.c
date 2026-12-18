#define _GNU_SOURCE
#include "n2t_client.h"
#include "capture_probe.h"
#include "xdg-shell-client.h"
#include <assert.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <wayland-client.h>

#ifdef N2T_WL_HAVE_DMABUF
#include "linux-dmabuf-v1-client.h"
#include <fcntl.h>
#include <gbm.h>

static struct zwp_linux_dmabuf_v1 *dmabuf;
static struct wl_buffer *created;
#endif

static struct wl_compositor *compositor;
static struct wl_shm *shm;
static struct wl_subcompositor *subs;
static struct wl_surface *popup;
static struct xdg_wm_base *wm;
static struct wl_seat *seat;
static struct wl_data_device_manager *manager;
static struct wl_data_offer *offer;
static struct wl_surface *surface;
static unsigned version = 2;
static bool suspended, capabilities, repositioned;
static bool configured, resized, key, button, motion, frame, entered, keymap;
static uint32_t frame_time;
static bool oversized;
static const char mime[] = "text/plain;charset=utf-8";

static void global(void *data, struct wl_registry *r, uint32_t id, const char *name, uint32_t v) {
    (void)data;
#define BIND(var, type, version)                                                                                  \
    if (!strcmp(name, type##_interface.name)) {                                                                   \
        assert(v >= version);                                                                                     \
        var = wl_registry_bind(r, id, &type##_interface, version);                                                \
    }
#ifdef N2T_WL_HAVE_DMABUF
    BIND(dmabuf, zwp_linux_dmabuf_v1, 4)
#endif
    BIND(compositor, wl_compositor, 4)
    BIND(shm, wl_shm, 1)
    BIND(subs, wl_subcompositor, 1)
    BIND(wm, xdg_wm_base, version)
    BIND(seat, wl_seat, 5)
    BIND(manager, wl_data_device_manager, 3)
}

static int event(const void *iface, void *proxy, uint32_t op, const struct wl_message *msg, union wl_argument *a) {
    const char *name = msg->name;
#ifdef N2T_WL_HAVE_DMABUF
    if (iface == &zwp_linux_buffer_params_v1_interface) {
        assert(!strcmp(name, "created"));
        created = (void *)a[0].o;
        return 0;
    }
#endif
    if (iface == &xdg_popup_interface && !strcmp(name, "repositioned")) {
        assert(a[0].u == 42);
        repositioned = true;
    }
    if (iface == &xdg_toplevel_interface && !strcmp(name, "wm_capabilities")) {
        assert(!configured && version >= 5);
        capabilities = true;
    }
    if (iface == &xdg_toplevel_interface && op == 0) {
        assert(capabilities == (version >= 5));
        bool activated = false;
        suspended = false;
        uint32_t *state;
        wl_array_for_each(state, a[2].a) {
            if (*state == XDG_TOPLEVEL_STATE_ACTIVATED) activated = true;
#ifdef XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION
            if (*state == XDG_TOPLEVEL_STATE_SUSPENDED) suspended = true;
#endif
        }
        assert(!suspended || (version == 6 && !activated));
        if (!configured) {
            assert(a[0].i == 64 && a[1].i == 48);
            configured = true;
        } else if (a[0].i == 96 && a[1].i == 80) resized = true;
    } else if (iface == &xdg_surface_interface) xdg_surface_ack_configure(proxy, a[0].u);
    else if (iface == &wl_keyboard_interface) {
        if (!strcmp(name, "keymap")) {
            char prefix[10];
            assert(a[0].u == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1 && a[2].u > 100);
            assert(pread(a[1].h, prefix, 10, 0) == 10 && !memcmp(prefix, "xkb_keymap", 10));
            close(a[1].h);
            keymap = true;
        } else if (!strcmp(name, "enter")) entered = (void *)a[1].o == surface;
        else if (!strcmp(name, "key")) key = entered && a[2].u == 30 && a[3].u == 1;
    } else if (iface == &wl_pointer_interface) {
        if (!strcmp(name, "motion")) motion = !a[1].f && !a[2].f;
        if (!strcmp(name, "enter")) assert((void *)a[1].o == popup);
        if (!strcmp(name, "button")) button = a[2].u == 0x110 && a[3].u == 1;
    } else if (iface == &wl_callback_interface) {
        assert(!suspended);
        frame_time = a[0].u;
        frame = true;
        wl_callback_destroy(proxy);
    } else if (iface == &wl_data_device_interface && !strcmp(name, "selection")) {
        assert(entered);
        offer = (void *)a[0].o;
    } else if (iface == &wl_data_source_interface && !strcmp(name, "send")) {
        assert(!strcmp(a[0].s, mime));
        if (oversized) {
            static const char bytes[32768 - 8 - (sizeof mime - 1) + 1];
            assert(write(a[1].h, bytes, sizeof bytes) == sizeof bytes);
            oversized = false;
        } else assert(write(a[1].h, "out", 3) == 3);
        close(a[1].h);
    }
    return 0;
}

#define LISTEN(obj, type)                                                                                         \
    assert(!wl_proxy_add_dispatcher((struct wl_proxy *)(obj), event, &type##_interface, NULL))
#ifdef N2T_WL_HAVE_DMABUF
static struct wl_buffer *gpu_buffer(struct wl_display *d, bool invert, uint32_t color) {
    int node = open("/dev/dri/renderD128", O_RDWR | O_CLOEXEC);
    assert(node >= 0);
    struct gbm_device *dev = gbm_create_device(node);
    assert(dev);
    struct gbm_bo *bo = gbm_bo_create(dev, 64, 48, GBM_FORMAT_XRGB8888, GBM_BO_USE_RENDERING | GBM_BO_USE_LINEAR);
    assert(bo);
    uint32_t stride;
    void *map = NULL;
    uint8_t *pixels = gbm_bo_map(bo, 0, 0, 64, 48, GBM_BO_TRANSFER_WRITE, &stride, &map);
    assert(pixels);
    for (int y = 0; y < 48; y++) {
        uint32_t *row = (uint32_t *)(pixels + y * stride);
        for (int x = 0; x < 64; x++) row[x] = (y >= 24) == invert ? color : ~color;
    }
    gbm_bo_unmap(bo, map);
    int fd = gbm_bo_get_fd(bo);
    assert(fd >= 0);
    uint64_t mod = gbm_bo_get_modifier(bo);
    struct zwp_linux_buffer_params_v1 *params = zwp_linux_dmabuf_v1_create_params(dmabuf);
    zwp_linux_buffer_params_v1_add(params, fd, 0, 0, gbm_bo_get_stride(bo), mod >> 32, mod);
    if (invert) {
        LISTEN(params, zwp_linux_buffer_params_v1);
        zwp_linux_buffer_params_v1_create(params, 64, 48, GBM_FORMAT_XRGB8888, ZWP_LINUX_BUFFER_PARAMS_V1_FLAGS_Y_INVERT);
        assert(wl_display_roundtrip(d) >= 0 && created);
    } else {
        created = zwp_linux_buffer_params_v1_create_immed(params, 64, 48, GBM_FORMAT_XRGB8888, 0);
    }
    zwp_linux_buffer_params_v1_destroy(params);
    close(fd);
    gbm_bo_destroy(bo);
    gbm_device_destroy(dev);
    close(node);
    return created;
}
#endif

static uint32_t repaint(struct wl_display *d, struct wl_buffer *buffer, uint32_t *pixels, uint32_t color) {
    uint32_t previous = frame_time;
    frame = false;
    pixels[3 * 64 + 2] = color;
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage_buffer(surface, 2, 3, 1, 1);
    LISTEN(wl_surface_frame(surface), wl_callback);
    wl_surface_commit(surface);
    while (!frame) assert(wl_display_dispatch(d) >= 0);
    return frame_time - previous;
}

static void send_selection(struct wl_display *d, struct wl_data_device *device) {
    struct wl_data_source *source = wl_data_device_manager_create_data_source(manager);
    LISTEN(source, wl_data_source);
    wl_data_source_offer(source, mime);
    wl_data_device_set_selection(device, source, 1);
    assert(wl_display_roundtrip(d) >= 0 && !oversized);
}

static int app(const char *mode) {
    assert(!getenv("DISPLAY") && !getenv("WAYLAND_SOCKET"));
    assert(!strncmp(getenv("WAYLAND_DISPLAY"), "n2t-wl-", 7) && getpgrp() == getpid());
#ifdef XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION
    if (!strcmp(mode, "immed") || !strcmp(mode, "hidden-shm")) version = 6;
    if (!strcmp(mode, "invert")) version = 5;
#endif
    struct wl_display *d = wl_display_connect(NULL);
    assert(d);
    struct wl_registry *reg = wl_display_get_registry(d);
    static const struct wl_registry_listener listener = {.global = global};
    wl_registry_add_listener(reg, &listener, NULL);
    assert(wl_display_roundtrip(d) >= 0 && compositor && wm && seat && shm && manager);
    LISTEN(wl_seat_get_keyboard(seat), wl_keyboard);
    LISTEN(wl_seat_get_pointer(seat), wl_pointer);
    struct wl_data_device *device = wl_data_device_manager_get_data_device(manager, seat);
    LISTEN(device, wl_data_device);
    surface = wl_compositor_create_surface(compositor);
    struct xdg_surface *xdg = xdg_wm_base_get_xdg_surface(wm, surface);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xdg);
    LISTEN(xdg, xdg_surface);
    LISTEN(top, xdg_toplevel);
    xdg_toplevel_set_title(top, "wl-test-title");
    wl_surface_commit(surface);
    assert(wl_display_roundtrip(d) >= 0 && configured);
    int fd = memfd_create("pixels", MFD_CLOEXEC);
    size_t size = 64 * 48 * 4, pool_size = size * (version == 6 ? 4 : 1);
    assert(fd >= 0 && !ftruncate(fd, pool_size));
    uint32_t *pixels = mmap(NULL, pool_size, PROT_WRITE, MAP_SHARED, fd, 0);
    assert(pixels != MAP_FAILED);
    for (int i = 0; i < 64 * 48; i++) pixels[i] = 0x00123456;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, pool_size);
    close(fd);
    struct wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, 64, 48, 256, WL_SHM_FORMAT_XRGB8888);
    struct wl_buffer *green = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_XRGB8888);
    struct wl_buffer *red = wl_shm_pool_create_buffer(pool, 4, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
    struct wl_buffer *first = buffer;
    if (!strcmp(mode, "software")) {
        assert(getenv("LIBGL_ALWAYS_SOFTWARE") && !strcmp(getenv("LIBGL_ALWAYS_SOFTWARE"), "1"));
#ifdef N2T_WL_HAVE_DMABUF
        assert(!dmabuf);
    } else if (strcmp(mode, "shm") && strcmp(mode, "hidden-shm") && !access("/dev/dri/renderD128", R_OK | W_OK)) {
        if (dmabuf) first = gpu_buffer(d, !strcmp(mode, "invert"), 0x123456);
        else fprintf(stderr, "wl dmabuf skipped (no EGL import)\n");
#endif
    }
    wl_surface_attach(surface, first, 0, 0);
    wl_surface_damage_buffer(surface, 2, 3, 7, 9);
    LISTEN(wl_surface_frame(surface), wl_callback);
    wl_surface_commit(surface);
    if (version == 6) {
        while (!frame) assert(wl_display_dispatch(d) >= 0);
        for (int i = 0; i < 2; i++) {
            while (!suspended) assert(wl_display_dispatch(d) >= 0);
            frame = false;
            LISTEN(wl_surface_frame(surface), wl_callback);
            for (int j = 0; j < 3; j++) {
                struct wl_buffer *latest = buffer;
                uint32_t color = 0xabcdef - i - 2 + j;
#ifdef N2T_WL_HAVE_DMABUF
                if (first != buffer) latest = gpu_buffer(d, false, color);
                else
#endif
                {
                    int offset = (j + 1) * size;
                    for (int k = 0; k < 64 * 48; k++) pixels[offset / 4 + k] = color;
                    latest = wl_shm_pool_create_buffer(pool, offset, 64, 48, 256, WL_SHM_FORMAT_XRGB8888);
                }
                wl_surface_attach(surface, latest, 0, 0);
                wl_surface_damage(surface, 0, 0, 1, 1);
                wl_surface_commit(surface);
                wl_buffer_destroy(latest);
            }
            assert(wl_display_roundtrip(d) >= 0 && !frame && suspended);
            assert(write(1, "H", 1) == 1);
            while (!frame) assert(wl_display_dispatch(d) >= 0);
        }
    }
    wl_shm_pool_destroy(pool);
    while (!(frame && key)) assert(wl_display_dispatch(d) >= 0);
    if (!strcmp(mode, "shm") || !strcmp(mode, "software")) {
        assert(repaint(d, buffer, pixels, 0xff0000) < 16);
        assert(repaint(d, buffer, pixels, 0x00ff00) >= 16);
        while (key) assert(wl_display_dispatch(d) >= 0);
        xdg_toplevel_set_title(top, "background");
        uint32_t elapsed = repaint(d, buffer, pixels, 0x0000ff);
        if (!strcmp(mode, "software")) assert(elapsed >= 600);
        else if (!strcmp(getenv("N2T_BACKGROUND_FPS"), "1")) assert(elapsed >= 1000);
        else assert(elapsed < 400);
        while (!key) assert(wl_display_dispatch(d) >= 0);
    }
    if (first != buffer) wl_buffer_destroy(first);
    struct wl_surface *sub = wl_compositor_create_surface(compositor);
    struct wl_subsurface *role = wl_subcompositor_get_subsurface(subs, sub, surface);
    wl_subsurface_set_position(role, 4, 5);
    popup = wl_compositor_create_surface(compositor);
    struct xdg_surface *menu = xdg_wm_base_get_xdg_surface(wm, popup);
    LISTEN(menu, xdg_surface);
    struct xdg_positioner *pos = xdg_wm_base_create_positioner(wm);
    xdg_positioner_set_size(pos, 1, 1);
    xdg_positioner_set_anchor_rect(pos, 4, 4, 2, 2);
    xdg_positioner_set_anchor(pos, XDG_POSITIONER_ANCHOR_LEFT);
    xdg_positioner_set_gravity(pos, XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    struct xdg_popup *menu_role = xdg_surface_get_popup(menu, xdg, pos);
    LISTEN(menu_role, xdg_popup);
#ifdef XDG_POPUP_REPOSITION_SINCE_VERSION
    if (version >= 3) {
        xdg_positioner_set_reactive(pos);
        xdg_popup_reposition(menu_role, pos, 42);
        assert(wl_display_roundtrip(d) >= 0 && repositioned);
    }
#endif
    wl_surface_commit(popup);
    assert(wl_display_roundtrip(d) >= 0);
    pixels[0] = 0x0000ff00;
    pixels[1] = 0x80800000;
    wl_surface_attach(sub, green, 0, 0);
    wl_surface_damage(sub, 0, 0, 1, 1);
    wl_surface_commit(sub);
    wl_surface_attach(popup, red, 0, 0);
    wl_surface_damage(popup, 0, 0, 1, 1);
    wl_surface_commit(popup);
    pixels[5 * 64 + 4] = 0x00abcd12;
    wl_surface_attach(surface, buffer, 0, 0);
    wl_surface_damage(surface, 4, 5, 1, 1);
    wl_surface_commit(surface);
    while (!(button && motion && resized && keymap && offer)) assert(wl_display_dispatch(d) >= 0);
    if (!strcmp(mode, "software")) {
        oversized = true;
        send_selection(d, device);
        /* Process the last bytes and EOF before checking the previous selection. */
        assert(wl_display_roundtrip(d) >= 0 && wl_display_roundtrip(d) >= 0);
    }
    int fds[2];
    assert(!pipe(fds));
    wl_data_offer_receive(offer, mime, fds[1]);
    close(fds[1]);
    assert(wl_display_flush(d) >= 0);
    char text[2];
    assert(read(fds[0], text, 2) == 2 && !memcmp(text, "in", 2));
    close(fds[0]);
    send_selection(d, device);
    xdg_toplevel_set_title(top, "copied");
    while (key) assert(wl_display_dispatch(d) >= 0);
    munmap(pixels, pool_size);
    wl_display_disconnect(d);
    return 0;
}

static n2t_client *viewer;
static uint32_t id;
static n2t_bytes next(uint16_t op) {
    for (;;) {
        n2t_header h;
        const uint8_t *p;
        size_t len;
        int fd;
        assert(n2t_client_step(viewer, 5000) == 1);
        assert(n2t_client_poll_frame(viewer, &h, &p, &len, &fd) == 1 && fd < 0);
        assert(h.opcode != N2T_OP_ERROR);
        if (h.opcode == N2T_OP_SURFACE_CONFIGURE) id = h.target_id;
        if (h.opcode == N2T_OP_FRAME_COMMIT) {
            n2t_frame_commit m;
            assert(n2t_decode_frame_commit(&m, p, len) > 0);
            assert(!n2t_client_frame_ack(viewer, id, m.sequence, 4));
        }
        if (h.opcode == op) return (n2t_bytes){p, len};
    }
}

static void title(const char *expected) {
    n2t_surface_title t;
    do {
        n2t_bytes b = next(N2T_OP_SURFACE_TITLE);
        assert(n2t_decode_surface_title(&t, b.data, b.len) > 0);
    } while (!t.title.len);
    assert(t.title.len == strlen(expected) && !memcmp(t.title.data, expected, t.title.len));
}

static void expect_pixel(const char *rgba) {
    n2t_bytes b = next(N2T_OP_RASTER_TILE);
    n2t_raster_tile tile;
    assert(n2t_decode_raster_tile(&tile, b.data, b.len) > 0);
    assert(tile.x == 2 && tile.y == 3 && tile.w == 1 && tile.h == 1);
    assert(!memcmp(tile.pixels.data, rgba, 4));
    next(N2T_OP_FRAME_COMMIT);
}

static void exercise(const char *self, const char *codec, const char *mode, const char *fps) {
    viewer = NULL;
    char dir[] = "/tmp/n2t-wl-XXXXXX";
    assert(mkdtemp(dir) && !setenv("XDG_RUNTIME_DIR", dir, 1));
    char path[128];
    snprintf(path, sizeof path, "%s/n2t.sock", dir);
    pid_t server = fork();
    assert(server >= 0);
    if (!server) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (!strcmp(mode, "software"))
            execl(BIN_DIR "/n2t-server", "n2t-server", "--socket", path, "--max-payload-len", "32768", NULL);
        else execl(BIN_DIR "/n2t-server", "n2t-server", "--socket", path, NULL);
        _exit(1);
    }
    for (int i = 0; i < 500 && !viewer; i++) {
        usleep(10000);
        viewer = n2t_client_connect_unix(path);
    }
    assert(viewer && !n2t_client_handshake(viewer, N2T_CLIENT_ROLE_VIEWER, N2T_CAP_RASTER_TILE, "wl-test"));
    assert(!n2t_client_session_create(viewer, "test"));
    n2t_bytes b = next(N2T_OP_SESSION_CREATE);
    n2t_session_create session;
    assert(n2t_decode_session_create(&session, b.data, b.len) > 0);
    char sid[16];
    snprintf(sid, sizeof sid, "%u", session.session_id);
    int counter = memfd_create("readbacks", 0), sync[2];
    assert(counter >= 0 && !pipe(sync));
    pid_t plugin = fork();
    assert(plugin >= 0);
    if (!plugin) {
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        probe(counter, BIN_DIR "/probe-wl.so");
        close(sync[0]);
        assert(dup2(sync[1], 1) == 1);
        close(sync[1]);
        setenv("WAYLAND_DISPLAY", "host", 1);
        setenv("WAYLAND_SOCKET", "99", 1);
        assert(!setenv("N2T_BACKGROUND_FPS", fps, 1));
        if (!strcmp(fps, "0"))
            execl(BIN_DIR "/n2t-wl", "n2t-wl", "--session", sid, "--width", "64", "--height", "48",
                  "--no-throttle", "--", self, mode, NULL);
        else if (codec)
            execl(BIN_DIR "/n2t-wl", "n2t-wl", "--session", sid, "--width", "64", "--height", "48",
                  "--no-shm", "--compress", codec, "--", self, mode, NULL);
        else
            execl(BIN_DIR "/n2t-wl", "n2t-wl", "--session", sid, "--width", "64", "--height", "48",
                  "--software", "--background-fps", "0", "--command", self, mode, NULL);
        _exit(1);
    }
    close(sync[1]);
    title("wl-test-title");
    b = next(N2T_OP_RASTER_TILE);
    n2t_raster_tile tile;
    assert(n2t_decode_raster_tile(&tile, b.data, b.len) > 0);
    /* The server replays a full snapshot before it has an acknowledged base. */
    assert(tile.format == N2T_PIXEL_FORMAT_RGBA8 && tile.w == 64 && tile.h == 48);
    for (int y = 0; y < 48; y++)
        for (int x = 0; x < 64; x++) {
            const char *rgba = x >= 2 && x < 9 && y >= 3 && y < 12 ? "\x12\x34\x56\xff" : "\0\0\0\0";
            assert(!memcmp(tile.pixels.data + y * tile.stride + x * 4, rgba, 4));
        }
    next(N2T_OP_FRAME_COMMIT);
#ifdef XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION
    if (!strcmp(mode, "immed") || !strcmp(mode, "hidden-shm")) {
        off_t before = captures(counter);
        char method;
        assert(before == 1 && pread(counter, &method, 1, 0) == 1);
        if (!strcmp(mode, "hidden-shm")) assert(method == 'W');
        else if (method != 'G') fprintf(stderr, "wl DMA-BUF suspension skipped (using SHM)\n");
        for (int i = 0; i < 2; i++) {
            assert(!n2t_client_surface_detach(viewer, id) && !n2t_client_flush(viewer, 1000));
            char signal;
            assert(read(sync[0], &signal, 1) == 1 && signal == 'H');
            if (!i) usleep(1100000);
            assert(captures(counter) == before);
            int64_t start = milliseconds();
            assert(!n2t_client_surface_attach(viewer, id));
            next(N2T_OP_FRAME_COMMIT);
            b = next(N2T_OP_RASTER_TILE);
            assert(n2t_decode_raster_tile(&tile, b.data, b.len) > 0);
            assert(tile.w == 64 && tile.h == 48 && !tile.x && !tile.y);
            assert(!memcmp(tile.pixels.data, i ? "\xab\xcd\xee\xff" : "\xab\xcd\xef\xff", 4));
            next(N2T_OP_FRAME_COMMIT);
            assert(milliseconds() - start < 400 && captures(counter) == ++before);
        }
    }
#endif
    close(sync[0]);
    close(counter);
    assert(!n2t_client_send_focus(viewer, id, true));
    assert(!n2t_client_clipboard_set(viewer, id, mime, (n2t_bytes){(uint8_t *)"in", 2}));
    assert(!n2t_client_send_key(viewer, id, &(n2t_key_event){4, 0, N2T_KEY_ACTION_PRESS}));
    if (!strcmp(mode, "shm") || !strcmp(mode, "software")) {
        expect_pixel("\xff\x00\x00\xff");
        expect_pixel("\x00\xff\x00\xff");
        assert(!n2t_client_send_focus(viewer, id, false));
        assert(!n2t_client_send_key(viewer, id, &(n2t_key_event){4, 0, N2T_KEY_ACTION_RELEASE}));
        title("background");
        if (!strcmp(mode, "software")) {
            usleep(600000);
            assert(!n2t_client_send_focus(viewer, id, true));
        }
        expect_pixel("\x00\x00\xff\xff");
        if (!strcmp(mode, "shm")) assert(!n2t_client_send_focus(viewer, id, true));
        assert(!n2t_client_send_key(viewer, id, &(n2t_key_event){4, 0, N2T_KEY_ACTION_PRESS}));
    }
    b = next(N2T_OP_RASTER_TILE);
    assert(n2t_decode_raster_tile(&tile, b.data, b.len) > 0);
    assert(tile.x == 4 && tile.y == 5 && tile.w == 1 && tile.h == 1);
    assert(!memcmp(tile.pixels.data, "\x80\x7f\x00\xff", 4));
    next(N2T_OP_FRAME_COMMIT);
    assert(!n2t_client_send_resize(viewer, id, 96, 80, 1));
    assert(!n2t_client_send_pointer(viewer, id, &(n2t_pointer_event){4, 5, 1, N2T_POINTER_ACTION_PRESS, 0}));
    title("copied");
    n2t_clipboard_data clip;
    for (int i = 0; i < 100; i++) {
        assert(!n2t_client_clipboard_get(viewer, id, mime));
        b = next(N2T_OP_CLIPBOARD_DATA);
        assert(n2t_decode_clipboard_data(&clip, b.data, b.len) > 0);
        if (clip.data.len == 3) break;
        usleep(10000);
    }
    assert(clip.data.len == 3 && !memcmp(clip.data.data, "out", 3));
    assert(!n2t_client_send_key(viewer, id, &(n2t_key_event){4, 0, N2T_KEY_ACTION_RELEASE}));
    assert(!n2t_client_flush(viewer, 1000));
    int status;
    assert(waitpid(plugin, &status, 0) == plugin && status == 0);
    n2t_client_destroy(viewer);
    assert(!kill(server, SIGTERM) && waitpid(server, &status, 0) == server);
    assert(waitpid(-1, NULL, WNOHANG) == -1 && errno == ECHILD);
    assert(!rmdir(dir));
}

int main(int argc, char **argv) {
    alarm(30);
    if (argc == 2) return app(argv[1]);
    assert(!prctl(PR_SET_CHILD_SUBREAPER, 1));
    exercise(argv[0], "raw", "immed", "2");
    exercise(argv[0], "lz4", "invert", "2");
    exercise(argv[0], "raw", "hidden-shm", "2");
    exercise(argv[0], "zstd", "shm", "1");
    exercise(argv[0], "raw", "shm", "off");
    exercise(argv[0], NULL, "shm", "0"); /* --no-throttle wins. */
    exercise(argv[0], NULL, "software", "false"); /* --background-fps 0 wins. */
    puts("wl ok");
}
