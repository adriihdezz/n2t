#define _GNU_SOURCE
#include "n2t_client.h"
#define n2t_shm_attach n2t_unused_map
#include "n2t_shm.h"
#undef n2t_shm_attach
#include "wl_dmabuf.h"
#include "xdg-shell-protocol.h"
#include "viewporter-protocol.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pixman.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/signalfd.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wayland-server.h>
#include <xkbcommon/xkbcommon.h>

typedef struct wl_resource Resource;
typedef struct Surface Surface;
typedef pixman_region32_t Region;
typedef struct {
    int w, h, x, y, aw, ah, dx, dy, anchor, gravity;
} Position;

struct Surface {
    Resource *wl, *xdg, *role, *buffer, *viewport;
    struct wl_listener lost;
    Surface *parent;
    struct wl_list link, children, pending, cached;
    Region damage, pixels, staged, input;
    pixman_image_t *image, *next;
    int x, y, dx, dy, w, h, scale, gx, gy, dw, dh, nw, nh;
    double sx, sy, sw, sh;
    pixman_transform_t transform;
    bool attached, changed, sync, below, popup, configured, mapped, has_input;
};

static struct wl_display *display;
static struct wl_list roots, keyboards, pointers, outputs, devices, ready;
static Surface *focus, *hover, *grab;
static struct xkb_keymap *keymap;
static n2t_shm keys, shared;
static n2t_client *client;
static uint32_t session, target;
static int width = 960, height = 640, codec, failure, bg_fps = 2;
static bool use_shm, busy, quit, software, focused = true, throttle = true, hidden;
static bool input_pending, early_frame;
static uint32_t last_mods;
static n2t_wl_dmabuf *gpu;
static uint64_t sequence;
static pixman_image_t *canvas;
static Region dirty;
static const char mime[] = "text/plain;charset=utf-8";
static int copy_fd = -1, paste_fd = -1;
static uint8_t *copy_data, *paste_data;
static size_t copied, remaining, written;

static uint32_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000u + t.tv_nsec / 1000000;
}

static uint32_t serial(void) { return wl_display_next_serial(display); }
static void *data(Resource *r) { return r ? wl_resource_get_user_data(r) : NULL; }
static bool owns(Resource *r, Surface *s) {
    return s && wl_resource_get_client(r) == wl_resource_get_client(s->wl);
}

static void enter(Resource *r, Surface *s) {
    struct wl_array empty = {0};
    wl_keyboard_send_enter(r, serial(), s->wl, &empty);
    wl_keyboard_send_modifiers(r, serial(), last_mods, 0, 0, 0);
}

static void offer_text(Resource *device);

static void activate(Surface *s) {
    if (focus == s) return;
    Resource *r;
    wl_resource_for_each(r, &keyboards) {
        if (owns(r, focus)) wl_keyboard_send_leave(r, serial(), focus->wl);
        if (owns(r, s)) enter(r, s);
    }
    focus = s;
    wl_resource_for_each(r, &devices) if (owns(r, s)) offer_text(r);
}

static uint32_t xkb_mods(uint32_t n2t_mods) {
    static const char *const mods[] = {XKB_MOD_NAME_SHIFT, XKB_MOD_NAME_CTRL, XKB_MOD_NAME_ALT, XKB_MOD_NAME_LOGO};
    uint32_t mask = 0;
    for (int i = 0; i < 4; i++) {
        unsigned bit = xkb_keymap_mod_get_index(keymap, mods[i]);
        if (bit < 32 && (n2t_mods & (1u << i))) mask |= 1u << bit;
    }
    return mask;
}

static void key(n2t_key_event k) {
    /* USB keyboard page in physical XKB key names, independent of layout. */
    static const char *names[] = {
        [4] = "AC01", "AB05", "AB03", "AC03", "AD03", "AC04", "AC05", "AC06", "AD08", "AC07", "AC08",
        "AC09",       "AB07", "AB06", "AD09", "AD10", "AD01", "AD04", "AC02", "AD05", "AD07", "AB04",
        "AD02",       "AB02", "AD06", "AB01", "AE01", "AE02", "AE03", "AE04", "AE05", "AE06", "AE07",
        "AE08",       "AE09", "AE10", "RTRN", "ESC",  "BKSP", "TAB",  "SPCE", "AE11", "AE12", "AD11",
        "AD12",       "BKSL", "BKSL", "AC10", "AC11", "TLDE", "AB08", "AB09", "AB10", "CAPS", "FK01",
        "FK02",       "FK03", "FK04", "FK05", "FK06", "FK07", "FK08", "FK09", "FK10", "FK11", "FK12",
        "PRSC",       "SCLK", "PAUS", "INS",  "HOME", "PGUP", "DELE", "END",  "PGDN", "RGHT", "LEFT",
        "DOWN",       "UP",   "NMLK", "KPDV", "KPMU", "KPSU", "KPAD", "KPEN", "KP1",  "KP2",  "KP3",
        "KP4",        "KP5",  "KP6",  "KP7",  "KP8",  "KP9",  "KP0",  "KPDL", "LSGT", "MENU", [224] = "LCTL",
        "LFSH",       "LALT", "LWIN", "RCTL", "RTSH", "RALT", "RWIN"};
    unsigned id = k.hid_usage & 65535, page = k.hid_usage >> 16;
    if ((page && page != 7) || id >= 232 || !names[id] || k.action == N2T_KEY_ACTION_REPEAT) return;
    xkb_keycode_t code = xkb_keymap_key_by_name(keymap, names[id]);
    if (code == XKB_KEYCODE_INVALID || code < 8) return;
    uint32_t mask = xkb_mods(k.modifiers);
    last_mods = mask;
    Resource *r;
    wl_resource_for_each(r, &keyboards) if (owns(r, focus)) {
        wl_keyboard_send_modifiers(r, serial(), mask, 0, 0, 0);
        wl_keyboard_send_key(r, serial(), now(), code - 8, k.action);
        if (focused) input_pending = true;
    }
}

static Surface *hit(struct wl_list *list, double x, double y, Surface *parent) {
    Surface *s;
    for (int below = 0; below <= 1; below++) {
        wl_list_for_each_reverse(s, list, link) {
            if (!s->mapped || s->below != below) continue;
            Surface *found = hit(&s->children, x, y, s);
            if (found) return found;
        }
        if (parent && x >= parent->x && y >= parent->y && x < parent->x + parent->w && y < parent->y + parent->h &&
            (!parent->has_input ||
             pixman_region32_contains_point(&parent->input, x - parent->x, y - parent->y, NULL)))
            return parent;
    }
    return NULL;
}

static void pointer(n2t_pointer_event p, n2t_scroll_event *wheel) {
    static const unsigned buttons[] = {0, 0x110, 0x112, 0x111, 0x113, 0x114};
    if (!isfinite(p.x) || !isfinite(p.y)) return;
    Surface *s = wheel ? hover : p.action == N2T_POINTER_ACTION_LEAVE ? NULL : hit(&roots, p.x, p.y, NULL);
    if (grab && !wheel && p.action == N2T_POINTER_ACTION_PRESS) {
        Surface *parent = s;
        while (parent && parent != grab) parent = parent->parent;
        if (!parent) {
            xdg_popup_send_popup_done(grab->role);
            if (focused) input_pending = true;
            grab = NULL;
            return;
        }
    }
    Resource *r;
    wl_resource_for_each(r, &pointers) {
        if (!owns(r, hover) && !owns(r, s)) continue;
        if (hover != s && owns(r, hover)) wl_pointer_send_leave(r, serial(), hover->wl);
        if (owns(r, s)) {
            if (wheel) {
                if (focused && (wheel->dx || wheel->dy)) input_pending = true;
                uint32_t wmask = xkb_mods(wheel->modifiers);
                uint32_t previous = owns(r, focus) ? last_mods : 0;
                bool sync_mods = wmask != previous;
                if (sync_mods) {
                    Resource *kb;
                    wl_resource_for_each(kb, &keyboards) if (owns(kb, s))
                        wl_keyboard_send_modifiers(kb, serial(), wmask, 0, 0, 0);
                }
                if (wheel->dy) wl_pointer_send_axis(r, now(), 0, wl_fixed_from_double(-10 * wheel->dy));
                if (wheel->dx) wl_pointer_send_axis(r, now(), 1, wl_fixed_from_double(10 * wheel->dx));
                if (wl_resource_get_version(r) >= 5) wl_pointer_send_frame(r);
                if (sync_mods) {
                    Resource *kb;
                    wl_resource_for_each(kb, &keyboards) if (owns(kb, s))
                        wl_keyboard_send_modifiers(kb, serial(), previous, 0, 0, 0);
                }
                continue;
            } else {
                wl_fixed_t x = wl_fixed_from_double(p.x - s->x), y = wl_fixed_from_double(p.y - s->y);
                if (hover != s) wl_pointer_send_enter(r, serial(), s->wl, x, y);
                wl_pointer_send_motion(r, now(), x, y);
                bool button = (p.action == N2T_POINTER_ACTION_PRESS || p.action == N2T_POINTER_ACTION_RELEASE) &&
                              p.button && p.button < 6;
                if (button)
                    wl_pointer_send_button(r, serial(), now(), buttons[p.button], p.action == N2T_POINTER_ACTION_PRESS);
                if (focused && (button || p.action == N2T_POINTER_ACTION_MOVE)) input_pending = true;
            }
        }
        if (wl_resource_get_version(r) >= 5) wl_pointer_send_frame(r);
    }
    hover = s;
}

static void output(Resource *r) {
    wl_output_send_mode(r, WL_OUTPUT_MODE_CURRENT | WL_OUTPUT_MODE_PREFERRED, width, height, 60000);
    if (wl_resource_get_version(r) >= 2) {
        wl_output_send_scale(r, 1);
        wl_output_send_done(r);
    }
}

static void configure(Surface *s) {
    uint32_t flags[2] = {XDG_TOPLEVEL_STATE_MAXIMIZED};
    size_t count = 1;
    if (focused && !hidden) flags[count++] = XDG_TOPLEVEL_STATE_ACTIVATED;
#ifdef XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION
    int version = wl_resource_get_version(s->role);
    if (!s->configured && version >= XDG_TOPLEVEL_WM_CAPABILITIES_SINCE_VERSION)
        xdg_toplevel_send_wm_capabilities(s->role, &(struct wl_array){0});
    if (hidden && version >= XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION)
        flags[count++] = XDG_TOPLEVEL_STATE_SUSPENDED;
#endif
    struct wl_array states = {count * sizeof *flags, sizeof flags, flags};
    xdg_toplevel_send_configure(s->role, width, height, &states);
    xdg_surface_send_configure(s->xdg, serial());
    s->configured = true;
}

static void configure_roots(void) {
    Surface *s;
    wl_list_for_each(s, &roots, link) if (s->role && s->xdg && !s->popup && s->configured) configure(s);
}

static void resize(uint32_t w, uint32_t h) {
    if (canvas && w == (unsigned)width && h == (unsigned)height) return;
    if (!extent(w, h)) { failure = -EINVAL; return; }
    if (canvas) pixman_image_unref(canvas);
    canvas = pixman_image_create_bits(PIXMAN_a8b8g8r8, w, h, NULL, 0);
    if (!canvas) { failure = -ENOMEM; return; }
    width = w;
    height = h;
    Resource *r;
    wl_resource_for_each(r, &outputs) output(r);
    configure_roots();
    if (focus) pixman_region32_union_rect(&dirty, &dirty, 0, 0, w, h);
}

/* Tie the backing to the image so synchronized subsurfaces can stage a separate commit. */
typedef struct {
    Resource *resource;
    struct wl_listener lost;
    struct wl_shm_buffer *shm;
    n2t_wl_buffer *dma;
} Backing;

static void lost_backing(struct wl_listener *listener, void *resource) {
    Backing *b = wl_container_of(listener, b, lost);
    (void)resource;
    wl_list_remove(&listener->link);
    b->resource = NULL;
}

static void release_backing(pixman_image_t *image, void *data) {
    Backing *b = data;
    (void)image;
    if (b->resource) {
        wl_list_remove(&b->lost.link);
        if (!wl_resource_get_destroy_listener(b->resource, lost_backing)) wl_buffer_send_release(b->resource);
    }
    if (b->shm) wl_shm_buffer_unref(b->shm);
#ifdef N2T_WL_HAVE_DMABUF
    if (b->dma) n2t_wl_dmabuf_unref(b->dma);
#endif
    free(b);
}

static void acquire_pixels(pixman_image_t *image) {
    Backing *b = pixman_image_get_destroy_data(image);
    if (!b) return;
    int w = pixman_image_get_width(image), h = pixman_image_get_height(image);
    uint32_t *dst = pixman_image_get_data(image);
    if (b->shm) {
        int stride = wl_shm_buffer_get_stride(b->shm);
        wl_shm_buffer_begin_access(b->shm);
        uint8_t *src = wl_shm_buffer_get_data(b->shm);
        for (int y = 0; y < h; y++) memcpy(dst + y * w, src + (size_t)y * stride, w * 4);
        wl_shm_buffer_end_access(b->shm);
#ifdef N2T_WL_HAVE_DMABUF
    } else if (n2t_wl_dmabuf_read(gpu, b->dma, 0, 0, w, h, dst, w, NULL)) {
        memset(dst, 0, (size_t)w * h * 4);
#endif
    }
    pixman_image_set_destroy_function(image, NULL, NULL);
    release_backing(image, b);
}

static void paint(Surface *s, pixman_box32_t b) {
    Surface *c;
    wl_list_for_each(c, &s->children, link) if (c->mapped && c->below) paint(c, b);
    int x = b.x1 > s->x ? b.x1 : s->x, y = b.y1 > s->y ? b.y1 : s->y;
    int right = b.x2 < s->x + s->w ? b.x2 : s->x + s->w;
    int bottom = b.y2 < s->y + s->h ? b.y2 : s->y + s->h;
    if (x < right && y < bottom) {
        acquire_pixels(s->image);
        pixman_image_composite32(PIXMAN_OP_OVER, s->image, NULL, canvas, x - s->x, y - s->y, 0, 0, x, y, right - x,
                                 bottom - y);
    }
    wl_list_for_each(c, &s->children, link) if (c->mapped && !c->below) paint(c, b);
}

static int render(void) {
    pixman_region32_intersect_rect(&dirty, &dirty, 0, 0, width, height);
    if (!pixman_region32_not_empty(&dirty)) return 0;
    pixman_box32_t b = *pixman_region32_extents(&dirty);
    int w = b.x2 - b.x1, h = b.y2 - b.y1;
    pixman_image_fill_boxes(PIXMAN_OP_SRC, canvas, &(pixman_color_t){0}, 1, &b);
    Surface *s;
    wl_list_for_each(s, &roots, link) if (s->mapped) paint(s, b);
    uint32_t *src = pixman_image_get_data(canvas) + b.y1 * width + b.x1;
    int rc = 0;
    if (use_shm) {
        size_t size = (size_t)width * height * 4;
        if (shared.size != size) {
            n2t_shm_destroy(&shared);
            if ((rc = n2t_shm_create(size, &shared))) return rc;
        }
        uint32_t *dst = (uint32_t *)shared.data + b.y1 * width + b.x1;
        for (int i = 0; i < h; i++) memcpy(dst + i * width, src + i * width, w * 4);
        n2t_shm_attach a = {1, 0, size, width, height, width * 4, N2T_PIXEL_FORMAT_RGBA8};
        n2t_shm_damage d = {1, b.x1, b.y1, w, h, sequence + 1};
        rc = n2t_client_send_shm_attach(client, target, &a, shared.fd);
        if (!rc) rc = n2t_client_send_shm_damage(client, target, &d);
        busy = true;
    } else {
        unsigned rows = (n2t_client_get_info(client)->max_payload_len - 64) / (4 * w);
        if (!rows) return -EMSGSIZE;
        if (rows > (unsigned)h) rows = h;
        uint32_t *buf = malloc(rows * w * 4);
        if (!buf) return -ENOMEM;
        for (int y = 0; y < h && !rc; y += rows) {
            if (rows > (unsigned)(h - y)) rows = h - y;
            for (unsigned i = 0; i < rows; i++) memcpy(buf + i * w, src + (y + i) * width, w * 4);
            n2t_raster_tile t = {
                b.x1, b.y1 + y, w, rows, N2T_PIXEL_FORMAT_RGBA8, w * 4, {(uint8_t *)buf, w * rows * 4}};
            rc = n2t_client_send_raster_tile(client, target, &t, codec);
            if (!rc && y + (int)rows < h) rc = n2t_client_flush(client, 5000);
        }
        free(buf);
    }
    early_frame = false;
    pixman_region32_clear(&dirty);
    return rc ? rc : n2t_client_frame_commit(client, target, ++sequence);
}

static void invalidate(Surface *s) {
    if (s->mapped) pixman_region32_union_rect(&dirty, &dirty, s->x, s->y, s->w, s->h);
}

static void move_list(struct wl_list *to, struct wl_list *from) {
    wl_list_insert_list(to->prev, from);
    wl_list_init(from);
}

static bool synced(Surface *s) {
    for (; s && !s->popup; s = s->parent)
        if (s->sync) return true;
    return false;
}

static void apply(Surface *s, bool update) {
    Surface *p = s->parent, *c;
    int x = p ? p->x + s->dx : -s->gx, y = p ? p->y + s->dy : -s->gy;
    bool moved = x != s->x || y != s->y;
    bool visible = s->role && (p ? p->mapped : s->xdg != NULL && !s->popup);
    bool replaced = update && s->changed;
    bool mapped = visible && (replaced ? s->next : s->image);
    bool redraw = moved || mapped != s->mapped;
    if (update && s->image && mapped) redraw |= s->w != s->nw || s->h != s->nh;
    if (redraw) invalidate(s);
    s->x = x;
    s->y = y;
    if (replaced) {
        if (s->image) pixman_image_unref(s->image);
        s->image = s->next;
        s->next = NULL;
        s->changed = false;
    }
    if (update && s->image) {
        s->w = s->nw;
        s->h = s->nh;
        pixman_image_set_transform(s->image, &s->transform);
    }
    if (mapped && !s->mapped) {
        Resource *r;
        wl_resource_for_each(r, &outputs) if (owns(r, s)) wl_surface_send_enter(s->wl, r);
        if (!p) activate(s);
    }
    s->mapped = mapped;
    if (!mapped && hover == s) hover = NULL;
    if (!mapped && focus == s) activate(NULL);
    if (redraw && (!replaced || moved)) invalidate(s);
    if (update) {
        if (mapped) {
            pixman_region32_intersect_rect(&s->staged, &s->staged, 0, 0, s->w, s->h);
            pixman_region32_translate(&s->staged, x, y);
            /* Already queued damage and callback-only commits must stay paced. */
            pixman_box32_t bounds = {0, 0, width, height};
            if (input_pending && pixman_region32_contains_rectangle(&s->staged, &bounds) != PIXMAN_REGION_OUT) {
                input_pending = false;
                early_frame = true;
            }
            pixman_region32_union(&dirty, &dirty, &s->staged);
        }
        pixman_region32_clear(&s->staged);
        move_list(&ready, &s->cached);
    }
    wl_list_for_each(c, &s->children, link) apply(c, update && synced(c));
}

static void detach_buffer(Surface *s) {
    if (s->buffer) wl_list_remove(&s->lost.link);
    s->buffer = NULL;
}

static void lost_buffer(struct wl_listener *listener, void *buffer) {
    Surface *s = wl_container_of(listener, s, lost);
    (void)buffer;
    detach_buffer(s);
}

static void retain_buffer(Surface *s) {
    struct wl_shm_buffer *b = wl_shm_buffer_get(s->buffer);
    int w, h, stride = 0;
    pixman_format_code_t fmt = PIXMAN_a8b8g8r8;
    if (b) {
        w = wl_shm_buffer_get_width(b);
        h = wl_shm_buffer_get_height(b);
        stride = wl_shm_buffer_get_stride(b);
        fmt = wl_shm_buffer_get_format(b) == WL_SHM_FORMAT_XRGB8888 ? PIXMAN_x8r8g8b8 : PIXMAN_a8r8g8b8;
#ifdef N2T_WL_HAVE_DMABUF
    } else if (n2t_wl_dmabuf_is_buffer(s->buffer)) {
        n2t_wl_dmabuf_size(s->buffer, &w, &h);
#endif
    } else {
        wl_resource_post_error(s->wl, WL_SURFACE_ERROR_INVALID_SIZE, "unsupported buffer");
        return;
    }
    if (!extent(w, h) || (b && stride < w * 4)) {
        wl_resource_post_error(s->wl, WL_SURFACE_ERROR_INVALID_SIZE, "invalid buffer");
        return;
    }
    s->next = pixman_image_create_bits_no_clear(fmt, w, h, NULL, 0);
    if (!s->next) { failure = -ENOMEM; return; }
    Backing *backing = calloc(1, sizeof *backing);
    if (!backing) { failure = -ENOMEM; return; }
    backing->resource = s->buffer;
    backing->lost.notify = lost_backing;
    wl_resource_add_destroy_listener(s->buffer, &backing->lost);
    if (b) backing->shm = wl_shm_buffer_ref(b);
#ifdef N2T_WL_HAVE_DMABUF
    else backing->dma = n2t_wl_dmabuf_ref(s->buffer);
#endif
    pixman_image_set_destroy_function(s->next, release_backing, backing);
    detach_buffer(s);
}

static void commit(Surface *s) {
    if (s->role && s->xdg && !s->configured && !s->popup) configure(s);
    if (s->attached) {
        if (s->next) pixman_image_unref(s->next);
        s->next = NULL;
        s->changed = true;
        s->attached = false;
        if (s->buffer) retain_buffer(s);
    }
    pixman_image_t *img = s->changed ? s->next : s->image;
    if (img) {
        int w = pixman_image_get_width(img), h = pixman_image_get_height(img);
        double x = s->sx * s->scale, y = s->sy * s->scale;
        double sw = s->sw ? s->sw * s->scale : w, sh = s->sh ? s->sh * s->scale : h;
        if (x + sw > w || y + sh > h || sw < s->scale || sh < s->scale) {
            wl_resource_post_error(s->wl, WL_SURFACE_ERROR_INVALID_SIZE, "invalid viewport");
            return;
        }
        s->nw = s->dw ? s->dw : (int)sw / s->scale;
        s->nh = s->dh ? s->dh : (int)sh / s->scale;
        pixman_transform_init_scale(&s->transform, pixman_double_to_fixed(sw / s->nw),
                                    pixman_double_to_fixed(sh / s->nh));
        s->transform.matrix[0][2] = pixman_double_to_fixed(x);
        s->transform.matrix[1][2] = pixman_double_to_fixed(y);
        pixman_region32_intersect_rect(&s->pixels, &s->pixels, 0, 0, w, h);
        if (pixman_region32_not_empty(&s->pixels)) {
            pixman_box32_t b = *pixman_region32_extents(&s->pixels);
            int l = floor((b.x1 - x) * s->nw / sw), t = floor((b.y1 - y) * s->nh / sh);
            pixman_region32_union_rect(&s->damage, &s->damage, l, t, ceil((b.x2 - x) * s->nw / sw) - l,
                                       ceil((b.y2 - y) * s->nh / sh) - t);
        }
    }
    pixman_region32_union(&s->staged, &s->staged, &s->damage);
    pixman_region32_clear(&s->damage);
    pixman_region32_clear(&s->pixels);
    move_list(&s->cached, &s->pending);
    if (!synced(s)) apply(s, true);
}

static void callbacks(struct wl_list *list, bool send) {
    Resource *r, *tmp;
    wl_resource_for_each_safe(r, tmp, list) {
        if (send) wl_callback_send_done(r, now());
        wl_resource_destroy(r);
    }
}

static void unmap(Surface *s) {
    if (grab == s) grab = NULL;
    s->role = NULL;
    apply(s, false);
    if (focus) return;
    Surface *other;
    wl_list_for_each_reverse(other, &roots, link) if (other->mapped) {
        activate(other);
        break;
    }
}

static void destroy(Resource *r) {
    Surface *s = data(r);
    wl_list_remove(wl_resource_get_link(r));
    const char *type = wl_resource_get_class(r);
    if (!s || !strcmp(type, "wl_data_source")) return;
    if (!strcmp(type, "wl_region")) {
        pixman_region32_fini(data(r));
        free(s);
    } else if (!strcmp(type, "xdg_positioner")) free(s);
    else if (r == s->viewport) {
        s->viewport = NULL;
        s->dw = s->dh = s->sx = s->sy = s->sw = s->sh = 0;
    } else if (r == s->role) unmap(s);
    else if (r == s->xdg) s->xdg = NULL;
    else if (r == s->wl) {
        if (s->viewport) wl_resource_set_user_data(s->viewport, NULL);
        if (s->role) wl_resource_set_user_data(s->role, NULL);
        if (s->xdg) wl_resource_set_user_data(s->xdg, NULL);
        unmap(s);
        Surface *c;
        wl_list_for_each(c, &s->children, link) c->parent = NULL;
        move_list(&roots, &s->children);
        wl_list_remove(&s->link);
        detach_buffer(s);
        callbacks(&s->pending, false);
        callbacks(&s->cached, false);
        pixman_region32_fini(&s->damage);
        pixman_region32_fini(&s->pixels);
        pixman_region32_fini(&s->staged);
        pixman_region32_fini(&s->input);
        if (s->image) pixman_image_unref(s->image);
        if (s->next) pixman_image_unref(s->next);
        free(s);
    }
}

static int request(const void *, void *, uint32_t, const struct wl_message *, union wl_argument *);

static Resource *create(struct wl_client *c, const struct wl_interface *iface, int v, uint32_t id,
                        struct wl_list *list) {
    Resource *r = wl_resource_create(c, iface, v, id);
    if (!r) { wl_client_post_no_memory(c); return NULL; }
    wl_resource_set_dispatcher(r, request, iface, NULL, destroy);
    wl_list_init(wl_resource_get_link(r));
    if (list) wl_list_insert(list, wl_resource_get_link(r));
    return r;
}

static void bind_global(struct wl_client *c, void *iface, uint32_t v, uint32_t id) {
    Resource *r = create(c, iface, v, id, iface == &wl_output_interface ? &outputs : NULL);
    if (!r) return;
    if (iface == &wl_output_interface) {
        wl_output_send_geometry(r, 0, 0, width / 4, height / 4, 0, "n2t", "tab", 0);
        output(r);
    } else if (iface == &wl_seat_interface) {
        wl_seat_send_capabilities(r, WL_SEAT_CAPABILITY_KEYBOARD | WL_SEAT_CAPABILITY_POINTER);
        if (v >= 2) wl_seat_send_name(r, "n2t");
    }
}

static void offer_text(Resource *device) {
    Resource *offer = create(wl_resource_get_client(device), &wl_data_offer_interface,
                             wl_resource_get_version(device), 0, NULL);
    if (!offer) return;
    wl_data_device_send_data_offer(device, offer);
    wl_data_offer_send_offer(offer, mime);
    wl_data_device_send_selection(device, offer);
}

static void selection(Resource *source) {
    if (!source || !owns(source, focus) || !data(source)) return;
    int fds[2];
    if (pipe2(fds, O_CLOEXEC)) return;
    if (copy_fd >= 0) close(copy_fd);
    copy_fd = fds[0];
    copied = 0;
    fcntl(copy_fd, F_SETFL, O_NONBLOCK);
    wl_data_source_send_send(source, data(source), fds[1]);
    close(fds[1]);
}

static void copy(void) {
    size_t payload = n2t_client_get_info(client)->max_payload_len;
    size_t overhead = 8 + sizeof mime - 1;
    if (payload < overhead) {
        close(copy_fd);
        copy_fd = -1;
        return;
    }
    size_t limit = payload - overhead;
    if (!copy_data) copy_data = malloc(limit + 1);
    if (!copy_data) { failure = -ENOMEM; return; }
    ssize_t n = read(copy_fd, copy_data + copied, limit + 1 - copied);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    if (n > 0 && (copied += n) <= limit) return;
    if (!n) failure = n2t_client_clipboard_set(client, target, mime, (n2t_bytes){copy_data, copied});
    close(copy_fd);
    copy_fd = -1;
}

static void paste(void) {
    if (remaining) {
        ssize_t n = write(paste_fd, paste_data + written, remaining);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n > 0 && (remaining -= n)) {
            written += n;
            return;
        }
    }
    close(paste_fd);
    paste_fd = -1;
    written = remaining = 0;
    free(paste_data);
    paste_data = NULL;
}

static int offset(int anchor, int gravity, int span, int size, bool horizontal) {
    static const int direction[][2] = {{0, 0},   {0, -1}, {0, 1},  {-1, 0}, {1, 0},
                                       {-1, -1}, {-1, 1}, {1, -1}, {1, 1}};
    return (direction[anchor][!horizontal] + 1) * span / 2 + (direction[gravity][!horizontal] - 1) * size / 2;
}

static void configure_popup(Surface *s, Resource *role, Position *pos) {
    int x = pos->x + pos->dx + offset(pos->anchor, pos->gravity, pos->aw, pos->w, true);
    int y = pos->y + pos->dy + offset(pos->anchor, pos->gravity, pos->ah, pos->h, false);
    s->dx = x + s->parent->gx;
    s->dy = y + s->parent->gy;
    xdg_popup_send_configure(role, x, y, pos->w, pos->h);
    xdg_surface_send_configure(s->xdg, serial());
    s->configured = true;
}

static int bounded(int64_t v) { return v < -32767 ? -32767 : v > 32767 ? 32767 : v; }

#define IS(name) (iface == &name##_interface)
#define REQ(method) (!strcmp(msg->name, #method))
static int request(const void *iface, void *object, uint32_t opcode, const struct wl_message *msg,
                   union wl_argument *a) {
    (void)opcode;
    Resource *r = object, *child = NULL;
    struct wl_client *c = wl_resource_get_client(r);
    Surface *s = data(r);
    int v = wl_resource_get_version(r);
    if (REQ(destroy) || REQ(release)) { wl_resource_destroy(r); return 0; }
    /* All constructors in these protocols take a typed new_id first. */
    if (strchr(msg->signature, 'n') && msg->types[0]) {
        const struct wl_interface *type = msg->types[0];
        struct wl_list *list = REQ(get_keyboard)  ? &keyboards
                               : REQ(get_pointer) ? &pointers
                               : REQ(get_data_device) ? &devices
                               : REQ(frame)       ? &s->pending
                                                  : NULL;
        child = create(c, type, v < type->version ? v : type->version, a[0].n, list);
        if (!child) return 0;
    }
    if (REQ(create_surface)) {
        s = calloc(1, sizeof *s);
        if (!s) goto oom;
        s->wl = child;
        s->scale = 1;
        s->lost.notify = lost_buffer;
        pixman_region32_init(&s->damage);
        pixman_region32_init(&s->pixels);
        pixman_region32_init(&s->staged);
        pixman_region32_init(&s->input);
        wl_list_init(&s->children);
        wl_list_init(&s->pending);
        wl_list_init(&s->cached);
        wl_list_insert(roots.prev, &s->link);
        wl_resource_set_user_data(child, s);
    } else if (REQ(create_region) || REQ(create_positioner)) {
        void *ptr = calloc(1, REQ(create_region) ? sizeof(Region) : sizeof(Position));
        if (!ptr) goto oom;
        if (REQ(create_region)) pixman_region32_init(ptr);
        wl_resource_set_user_data(child, ptr);
    } else if (IS(wl_region)) {
        Region *reg = data(r), box;
        if (a[2].i < 1 || a[3].i < 1) return 0;
        pixman_region32_init_rect(&box, a[0].i, a[1].i, a[2].i, a[3].i);
        if (REQ(add)) pixman_region32_union(reg, reg, &box);
        else pixman_region32_subtract(reg, reg, &box);
        pixman_region32_fini(&box);
    } else if (IS(wl_surface)) {
        if (REQ(attach)) {
            detach_buffer(s);
            s->buffer = (Resource *)a[0].o;
            if (s->buffer) wl_resource_add_destroy_listener(s->buffer, &s->lost);
            s->attached = true;
        } else if (REQ(damage) || REQ(damage_buffer)) {
            Region *reg = REQ(damage) ? &s->damage : &s->pixels;
            int x = bounded(a[0].i), y = bounded(a[1].i);
            int right = bounded((int64_t)a[0].i + a[2].i), bottom = bounded((int64_t)a[1].i + a[3].i);
            if (right > x && bottom > y) pixman_region32_union_rect(reg, reg, x, y, right - x, bottom - y);
        } else if (REQ(set_input_region)) {
            s->has_input = a[0].o != NULL;
            if (s->has_input) pixman_region32_copy(&s->input, data((Resource *)a[0].o));
        } else if (REQ(set_buffer_scale)) {
            if (a[0].i < 1) goto invalid;
            s->scale = a[0].i;
        } else if (REQ(commit)) commit(s);
    } else if (REQ(get_viewport)) {
        s = data((Resource *)a[1].o);
        if (s->viewport) goto invalid;
        s->viewport = child;
        wl_resource_set_user_data(child, s);
    } else if (IS(wp_viewport)) {
        if (!s) goto invalid;
        if (REQ(set_destination)) {
            int w = a[0].i, h = a[1].i;
            if (!w && !h && !s->mapped) return 0; /* mpv probes before its first frame. */
            if (w == -1 && h == -1) w = h = 0;
            else if (w < 1 || h < 1 || w > 32767 || h > 32767) goto invalid;
            s->dw = w;
            s->dh = h;
        } else {
            s->sx = wl_fixed_to_double(a[0].f);
            s->sy = wl_fixed_to_double(a[1].f);
            s->sw = wl_fixed_to_double(a[2].f);
            s->sh = wl_fixed_to_double(a[3].f);
            if (s->sx == -1 && s->sy == -1 && s->sw == -1 && s->sh == -1) s->sx = s->sy = s->sw = s->sh = 0;
            else if (s->sx < 0 || s->sy < 0 || s->sw <= 0 || s->sh <= 0) goto invalid;
        }
    } else if (REQ(get_xdg_surface)) {
        s = data((Resource *)a[1].o);
        if (s->xdg || s->role) goto invalid;
        s->xdg = child;
        wl_resource_set_user_data(child, s);
    } else if (IS(xdg_positioner)) {
        Position *p = data(r);
        if (REQ(set_reactive) || REQ(set_parent_size) || REQ(set_parent_configure)) return 0;
        int x = bounded(a[0].i);
        if (REQ(set_size)) { p->w = x; p->h = bounded(a[1].i); }
        if (REQ(set_anchor_rect)) {
            p->x = x;
            p->y = bounded(a[1].i);
            p->aw = bounded(a[2].i);
            p->ah = bounded(a[3].i);
        }
        if (REQ(set_offset)) { p->dx = x; p->dy = bounded(a[1].i); }
        if (REQ(set_anchor) && a[0].u <= 8) p->anchor = x;
        if (REQ(set_gravity) && a[0].u <= 8) p->gravity = x;
    } else if (REQ(get_toplevel) || REQ(get_popup) || REQ(get_subsurface)) {
        bool sub = REQ(get_subsurface);
        if (sub) s = data((Resource *)a[1].o);
        if (!s || s->role || (sub && s->xdg)) goto invalid;
        s->popup = REQ(get_popup);
        s->sync = sub;
        s->configured = false;
        if (sub || s->popup) {
            Surface *p = data((Resource *)a[sub ? 2 : 1].o);
            if (!p) goto invalid;
            int depth = 0;
            for (Surface *q = p; q; q = q->parent)
                if (q == s || ++depth > 128) goto invalid;
            s->parent = p;
            wl_list_remove(&s->link);
            struct wl_list *at = p->children.prev;
            Surface *sibling;
            if (sub) wl_list_for_each(sibling, &p->children, link) if (sibling->popup) {
                at = sibling->link.prev;
                break;
            }
            wl_list_insert(at, &s->link);
            if (s->popup) {
                Position *pos = data((Resource *)a[2].o);
                if (pos->w <= 0 || pos->h <= 0) goto invalid;
                configure_popup(s, child, pos);
            }
        }
        s->role = child;
        wl_resource_set_user_data(child, s);
#ifdef XDG_POPUP_REPOSITION_SINCE_VERSION
    } else if (IS(xdg_popup) && REQ(reposition)) {
        Position *pos = data((Resource *)a[0].o);
        if (!s || !s->parent || !s->xdg || pos->w <= 0 || pos->h <= 0) goto invalid;
        xdg_popup_send_repositioned(r, a[1].u);
        configure_popup(s, r, pos);
#endif
    } else if (IS(wl_subsurface) && s && s->parent) {
        if (REQ(set_position)) {
            s->dx = bounded(a[0].i);
            s->dy = bounded(a[1].i);
        } else if (REQ(set_sync) || REQ(set_desync)) {
            s->sync = REQ(set_sync);
            if (!synced(s)) apply(s, true);
        } else {
            Surface *ref = data((Resource *)a[0].o), *p = s->parent;
            if (ref == s || (ref != p && (ref->popup || ref->parent != p))) goto invalid;
            bool below = REQ(place_below);
            invalidate(s);
            wl_list_remove(&s->link);
            s->below = ref == p ? below : ref->below;
            struct wl_list *at = ref == p ? &p->children : &ref->link;
            wl_list_insert(below ? at->prev : at, &s->link);
        }
    } else if (REQ(grab) && s) grab = s;
    else if (REQ(set_window_geometry) && s) {
        s->gx = bounded(a[0].i);
        s->gy = bounded(a[1].i);
    } else if (REQ(set_title) && s && *a[0].s) {
        failure = n2t_client_surface_title(client, target, a[0].s);
    } else if (REQ(get_keyboard)) {
        wl_keyboard_send_keymap(child, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, keys.fd, keys.size);
        if (v >= 4) wl_keyboard_send_repeat_info(child, 25, 400);
        if (owns(child, focus)) enter(child, focus);
    } else if (REQ(get_data_device)) {
        if (owns(child, focus)) offer_text(child);
    } else if (IS(wl_data_source) && REQ(offer)) {
        if (!strcmp(a[0].s, mime)) wl_resource_set_user_data(r, (void *)mime);
        else if (!s && !strcmp(a[0].s, "text/plain")) wl_resource_set_user_data(r, "text/plain");
    } else if (REQ(set_selection)) selection((Resource *)a[0].o);
    else if (REQ(receive)) {
        if (paste_fd >= 0 || !owns(r, focus) || strcmp(a[0].s, mime)) close(a[1].h);
        else {
            paste_fd = a[1].h;
            fcntl(paste_fd, F_SETFL, O_NONBLOCK);
            failure = n2t_client_clipboard_get(client, target, mime);
        }
    }
    return 0;
invalid:
    wl_resource_post_error(r, 0, "invalid %s", msg->name);
    return 0;
oom:
    wl_client_post_no_memory(c);
    return 0;
}

#define DECODE(type)                                                                                              \
    n2t_##type m;                                                                                                 \
    if (n2t_decode_##type(&m, p, len) != (int)len) return -EPROTO
static int receive(int timeout) {
    int rc = n2t_client_step(client, timeout);
    if (rc <= 0) return timeout && !rc ? -ETIMEDOUT : rc;
    n2t_header h;
    const uint8_t *p;
    size_t len;
    int fd;
    if (n2t_client_poll_frame(client, &h, &p, &len, &fd) != 1) return -EPROTO;
    if (fd >= 0) close(fd);
    if (h.opcode == N2T_OP_VISIBILITY_EVENT && h.target_id != target) return -EPROTO;
    if (h.opcode == N2T_OP_ERROR) {
        DECODE(error);
        if (m.failed_opcode == N2T_OP_CLIPBOARD_GET) {
            paste();
            return 1;
        }
        if (m.failed_opcode == N2T_OP_CLIPBOARD_SET) return 1;
        fprintf(stderr, "n2t-wl: %s (%d)\n", n2t_opcode_name(m.failed_opcode), m.code);
        return -EPROTO;
    }
    if (!session && h.opcode == N2T_OP_SESSION_CREATE) {
        DECODE(session_create);
        session = m.session_id;
    } else if (!target && h.opcode == N2T_OP_SURFACE_CREATE && h.target_id == session) {
        DECODE(surface_create);
        target = m.surface_id;
        resize(m.width, m.height);
    } else if (target && h.target_id == target) {
#define EVENT(op, type, action)                                                                                   \
    if (h.opcode == N2T_OP_##op) {                                                                                \
        DECODE(type);                                                                                             \
        action;                                                                                                   \
    }
        EVENT(KEY_EVENT, key_event, key(m))
        EVENT(TEXT_INPUT, text_input, if (focused && m.text.len) input_pending = true)
        EVENT(POINTER_EVENT, pointer_event, pointer(m, NULL))
        EVENT(SCROLL_EVENT, scroll_event, pointer((n2t_pointer_event){0}, &m))
        EVENT(FOCUS_EVENT, focus_event, {
            focused = m.focused != 0;
            if (!focused) input_pending = early_frame = false;
            configure_roots();
        })
        EVENT(VISIBILITY_EVENT, visibility_event, {
            if (hidden && m.visible) {
                pixman_region32_union_rect(&dirty, &dirty, 0, 0, width, height);
                early_frame = true;
            }
            hidden = throttle && !m.visible;
            if (hidden) input_pending = early_frame = false;
            configure_roots();
        })
        EVENT(RESIZE_EVENT, resize_event, resize(m.width, m.height))
        EVENT(SURFACE_CONFIGURE, surface_configure, resize(m.width, m.height))
        EVENT(SHM_RELEASE, shm_release, busy = false)
        if (h.opcode == N2T_OP_SURFACE_DESTROY) quit = true;
        if (h.opcode == N2T_OP_CLIPBOARD_DATA) {
            DECODE(clipboard_data);
            if (paste_fd < 0 || !m.data.len) {
                paste();
                return 1;
            }
            paste_data = malloc(m.data.len);
            if (!paste_data) return -ENOMEM;
            memcpy(paste_data, m.data.data, m.data.len);
            remaining = m.data.len;
        }
    }
    return 1;
}

static int connect_server(const char *url, uint64_t caps) {
    client = n2t_client_connect_uri(url, NULL);
    if (!client) return -errno;
    int rc = n2t_client_handshake(client, N2T_CLIENT_ROLE_PLUGIN, caps, "n2t-wl");
    if (rc) return rc;
    caps = n2t_client_get_info(client)->caps;
    focused = !(caps & N2T_CAP_VISIBILITY);
    use_shm = caps & N2T_CAP_SHM;
    if (!(caps & N2T_CAP_RASTER_TILE)) return -ENOTSUP;
    if (codec < 0) codec = caps & N2T_CAP_LZ4 ? N2T_FLAG_COMPRESSED_LZ4 : N2T_FLAG_COMPRESSED_ZSTD;
    rc = session ? n2t_client_session_attach(client, session, false) : n2t_client_session_create(client, "Wayland");
    if (rc) return rc;
    while (!session)
        if ((rc = receive(10000)) < 0) return rc;
    rc = n2t_client_surface_create(client, session, width, height, 1);
    if (rc) return rc;
    while (!target)
        if ((rc = receive(10000)) < 0) return rc;
    return failure;
}

static int loop(int signals, pid_t pid) {
    struct wl_event_loop *events = wl_display_get_event_loop(display);
    uint32_t last = 0;
    while (!failure && !quit) {
        int rc;
        while ((rc = receive(0)) > 0 && !quit && !failure) {}
        if (rc < 0) return rc;
        if (quit || failure) break;
        int delay = -1;
        bool background = !focused && throttle;
        bool paused = hidden || (background && !bg_fps && sequence);
        if (!paused && !busy && !n2t_client_want_write(client) &&
            (!wl_list_empty(&ready) || pixman_region32_not_empty(&dirty))) {
            uint32_t interval = background && bg_fps ? (uint32_t)(1000 / bg_fps) : 16u;
            uint32_t elapsed = now() - last;
            delay = early_frame || elapsed >= interval ? 0 : (int)(interval - elapsed);
        }
        if (!delay) {
            if ((rc = render())) return rc;
            callbacks(&ready, true);
            last = now();
            delay = -1;
        }
        struct pollfd fds[] = {{wl_event_loop_get_fd(events), POLLIN, 0},
                               {n2t_client_fd(client), POLLIN, 0},
                               {signals, POLLIN, 0},
                               {n2t_client_want_write(client) ? n2t_client_write_fd(client) : -1, POLLOUT, 0},
                               {copy_fd, POLLIN, 0},
                               {remaining ? paste_fd : -1, POLLOUT, 0}};
        wl_display_flush_clients(display);
        if (poll(fds, 6, delay) < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (fds[2].revents) {
            struct signalfd_siginfo info;
            if (read(signals, &info, sizeof info) != sizeof info) return -errno;
            if (info.ssi_signo != SIGCHLD) break;
            int status;
            if (waitpid(pid, &status, WNOHANG) == pid)
                return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        }
        if (fds[4].revents) copy();
        if (fds[5].revents) paste();
        if (fds[0].revents && wl_event_loop_dispatch(events, 0) < 0) return -errno;
    }
    return failure;
}

static int run(char **cmd) {
    struct xkb_context *ctx = xkb_context_new(0);
    if (!ctx) return -ENOMEM;
    keymap = xkb_keymap_new_from_names(ctx, NULL, 0);
    xkb_context_unref(ctx);
    if (!keymap) return -EINVAL;
    char *text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!text) return -ENOMEM;
    int rc = n2t_shm_create(strlen(text) + 1, &keys);
    if (!rc) memcpy(keys.data, text, keys.size);
    free(text);
    if (rc) return rc;
    display = wl_display_create();
    if (!display || wl_display_init_shm(display)) return -ENOMEM;
    wl_display_add_shm_format(display, WL_SHM_FORMAT_ARGB8888);
    wl_display_add_shm_format(display, WL_SHM_FORMAT_XRGB8888);
    char name[64];
    snprintf(name, sizeof name, "n2t-wl-%ld", (long)getpid());
    if (wl_display_add_socket(display, name)) {
        const char *fallback = wl_display_add_socket_auto(display);
        if (!fallback) return -EADDRNOTAVAIL;
        snprintf(name, sizeof name, "%s", fallback);
    }
#define GLOBAL(type, v)                                                                                           \
    if (!wl_global_create(display, &type##_interface, v, (void *)&type##_interface, bind_global)) return -ENOMEM
    GLOBAL(wl_compositor, 4);
    GLOBAL(wp_viewporter, 1);
    GLOBAL(wl_subcompositor, 1);
    GLOBAL(wl_output, 2);
#ifdef XDG_TOPLEVEL_STATE_SUSPENDED_SINCE_VERSION
    GLOBAL(xdg_wm_base, 6);
#else
    GLOBAL(xdg_wm_base, 2);
#endif
    GLOBAL(wl_seat, 5);
    GLOBAL(wl_data_device_manager, 3);
    sigset_t mask, old;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    sigaddset(&mask, SIGCHLD);
    if (sigprocmask(SIG_BLOCK, &mask, &old)) return -errno;
    int signals = signalfd(-1, &mask, SFD_CLOEXEC);
    if (signals < 0) return -errno;
#ifdef N2T_WL_HAVE_DMABUF
    if (!software) gpu = n2t_wl_dmabuf_init(display);
#endif
    pid_t pid = fork();
    if (pid < 0) return -errno;
    if (!pid) {
        if (setpgid(0, 0) || sigprocmask(SIG_SETMASK, &old, NULL)) _exit(126);
        signal(SIGPIPE, SIG_DFL);
        unsetenv("DISPLAY");
        unsetenv("WAYLAND_SOCKET");
        const char *vars[] = {"GDK_BACKEND", "QT_QPA_PLATFORM", "SDL_VIDEODRIVER", "SDL_VIDEO_DRIVER",
                              "EGL_PLATFORM", "CLUTTER_BACKEND", NULL};
        for (int i = 0; vars[i]; i++)
            if (setenv(vars[i], "wayland", 1)) _exit(126);
        if (setenv("WAYLAND_DISPLAY", name, 1) || setenv("MOZ_ENABLE_WAYLAND", "1", 1) ||
            setenv("MOZ_NO_REMOTE", "1", 0) || setenv("MOZ_DBUS_REMOTE", "0", 0) ||
            (!gpu && setenv("LIBGL_ALWAYS_SOFTWARE", "1", 1)))
            _exit(126);
        execvp(*cmd, cmd);
        perror(*cmd);
        _exit(127);
    }
    setpgid(pid, pid);
    rc = loop(signals, pid);
    if (!kill(-pid, SIGTERM)) {
        for (int i = 0; i < 50 && !kill(-pid, 0); i++) {
            waitpid(pid, NULL, WNOHANG);
            usleep(10000);
        }
        kill(-pid, SIGKILL);
    }
    waitpid(pid, NULL, 0);
    close(signals);
    return rc;
}

static int background_fps(const char *value) {
    char *end;
    unsigned long long n = strtoull(value, &end, 10);
    return n > 60 || *end || *value < '0' || *value > '9' ? -1 : (int)n;
}

int main(int argc, char **argv) {
    const char *background = getenv("N2T_BACKGROUND_FPS");
    const char *url = "unix://";
    uint64_t caps = N2T_CAP_VISIBILITY | N2T_CAP_SHARING | N2T_CAP_RASTER_TILE |
                    N2T_CAP_SHM | N2T_CAP_LZ4 | N2T_CAP_ZSTD;
    codec = -1;
    int i = 1;
    while (i < argc && argv[i][0] == '-') {
        char *opt = argv[i++];
        if (!strcmp(opt, "--") || !strcmp(opt, "--command")) break;
        if (!strcmp(opt, "--software")) { software = true; continue; }
        if (!strcmp(opt, "--no-shm")) { caps &= ~N2T_CAP_SHM; continue; }
        if (!strcmp(opt, "--no-throttle")) { throttle = false; continue; }
        if (i == argc) goto usage;
        char *v = argv[i++];
        if (!strcmp(opt, "--connect")) url = v;
        else if (!strcmp(opt, "--compress")) {
            if (!strcmp(v, "raw")) codec = 0;
            else if (!strcmp(v, "lz4")) codec = N2T_FLAG_COMPRESSED_LZ4;
            else if (!strcmp(v, "zstd")) codec = N2T_FLAG_COMPRESSED_ZSTD;
            else if (strcmp(v, "auto")) goto usage;
        } else if (!strcmp(opt, "--background-fps")) {
            background = NULL;
            bg_fps = background_fps(v);
            if (bg_fps < 0) goto usage;
        } else {
            char *end;
            unsigned long long n = strtoull(v, &end, 10);
            if (!n || n > UINT32_MAX || *end || *v < '0' || *v > '9') goto usage;
            if (!strcmp(opt, "--session")) session = n;
            else if (!strcmp(opt, "--width")) width = n;
            else if (!strcmp(opt, "--height")) height = n;
            else goto usage;
        }
    }
    if (i == argc || !*argv[i] || !extent(width, height)) goto usage;
    if (background) {
        if (!strcmp(background, "off") || !strcmp(background, "false")) throttle = false;
        else {
            int fps = background_fps(background);
            if (fps >= 0) bg_fps = fps;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    wl_list_init(&roots);
    wl_list_init(&ready);
    pixman_region32_init(&dirty);
    wl_list_init(&keyboards);
    wl_list_init(&pointers);
    wl_list_init(&outputs);
    wl_list_init(&devices);
    int rc = connect_server(url, caps);
    if (!rc) rc = run(argv + i);
    if (display) {
        wl_display_destroy_clients(display);
        wl_display_destroy(display);
    }
#ifdef N2T_WL_HAVE_DMABUF
    n2t_wl_dmabuf_destroy(gpu);
#endif
    if (target && !quit && !n2t_client_surface_destroy(client, target)) n2t_client_flush(client, 1000);
    if (client) n2t_client_destroy(client);
    if (canvas) pixman_image_unref(canvas);
    pixman_region32_fini(&dirty);
    n2t_shm_destroy(&shared);
    n2t_shm_destroy(&keys);
    xkb_keymap_unref(keymap);
    free(copy_data);
    free(paste_data);
    if (rc < 0) fprintf(stderr, "n2t-wl: %s\n", strerror(-rc));
    return rc < 0 ? 1 : rc;
usage:
    fprintf(stderr, "usage: n2t-wl [--connect URL] [--session ID] [--width W] [--height H] "
                    "[--compress auto|raw|lz4|zstd] [--no-shm] [--software] "
                    "[--background-fps N] [--no-throttle] [--] COMMAND [ARGS...]\n");
    return 2;
}
