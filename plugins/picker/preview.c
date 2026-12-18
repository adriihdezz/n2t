#include "preview.h"
#include "n2t_client.h"
#include "n2t_gui_render.h"

#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum connection { CONNECTING, READY, CLOSED };

struct picker_preview {
    SDL_Renderer *renderer;
    const n2t_gui_config *cfg;
    n2t_gui_renderer *scene;
    bool title_changed;
    SDL_Texture *image;
    int width, height;
    uint32_t root, selected, connecting_id;
    char *title;
    bool dirty, image_valid, pending, running, stopping;
    Uint64 next_start;

    char *uri;
    pthread_t worker;
    atomic_int state;
    n2t_client *client;
};

/* The SDK handshake waits for replies and destroying an SSH transport waits
 * for its child. Keep both off the SDL thread, including on rapid selection. */
static void disconnect_client(void *arg)
{
    picker_preview *p = arg;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    n2t_client_destroy(p->client);
    atomic_store(&p->state, CLOSED);
}

static void *connect_client(void *arg)
{
    picker_preview *p = arg;
    pthread_setcancelstate(PTHREAD_CANCEL_DISABLE, NULL);
    p->client = n2t_client_connect_uri(p->uri, NULL);
    pthread_cleanup_push(disconnect_client, p);
    uint64_t caps = N2T_CAP_DRAW_LIST | N2T_CAP_RASTER_TILE | N2T_CAP_COMPOSE |
                    N2T_CAP_LZ4 | N2T_CAP_ZSTD;
    if (!strncmp(p->uri, "ssh://", 6)) caps |= N2T_CAP_REMOTE_REPLAY;
    if (strncmp(p->uri, "unix://", 7)) caps |= N2T_CAP_DRAW_ZSTD;
    pthread_setcancelstate(PTHREAD_CANCEL_ENABLE, NULL);
    pthread_testcancel();
    if (p->client && !n2t_client_handshake(p->client, N2T_CLIENT_ROLE_SPECTATOR, caps, "picker") &&
        !n2t_client_session_attach(p->client, p->connecting_id, true)) {
        int rc = n2t_client_flush(p->client, 0);
        if (!rc || rc == -EAGAIN) {
            /* SDL drains any remaining output and owns the client until cancellation. */
            atomic_store(&p->state, READY);
            for (;;) pause();
        }
    }
    pthread_cleanup_pop(1);
    return NULL;
}

picker_preview *picker_preview_create(SDL_Renderer *renderer, const char *uri,
                                      const n2t_gui_config *cfg)
{
    if (!renderer || !uri || (strncmp(uri, "unix://", 7) && strncmp(uri, "ssh://", 6)))
        return NULL;
    picker_preview *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->renderer = renderer;
    p->uri = strdup(uri);
    p->cfg = cfg;
    if (!p->uri) {
        picker_preview_destroy(p);
        return NULL;
    }
    return p;
}

n2t_gui_renderer *picker_renderer(SDL_Renderer *renderer, const n2t_gui_config *cfg)
{
    const char *path = cfg ? cfg->font_path : NULL;
    float size = cfg ? cfg->font_size : 16;
    if (!n2t_gui_terminal_font(&path, &size)) return NULL;
    return n2t_gui_renderer_create(renderer, path, size, cfg ? &cfg->theme : NULL);
}

static void stop(picker_preview *p)
{
    if (p->running && !p->stopping) {
        p->stopping = true;
        pthread_cancel(p->worker);
    }
    n2t_gui_renderer_reset(p->scene);
    if (p->image) SDL_DestroyTexture(p->image);
    p->image = NULL;
    p->root = 0;
    free(p->title);
    p->title = NULL;
    p->dirty = true;
}

static void start(picker_preview *p)
{
    Uint64 now = SDL_GetTicks();
    if (now < p->next_start) return;
    /* The worker owns this ID until joined, even if the card scrolls away. */
    p->connecting_id = p->selected;
    p->stopping = false;
    atomic_store(&p->state, CONNECTING);
    int rc = pthread_create(&p->worker, NULL, connect_client, p);
    p->running = !rc;
    p->pending = rc == EAGAIN;
    /* Coalesce rapid SSH replacements without delaying a fresh viewer. */
    if (rc || !strncmp(p->uri, "ssh://", 6)) p->next_start = now + (rc ? 500 : 100);
}

void picker_preview_select(picker_preview *p, uint32_t session_id)
{
    if (!p || p->selected == session_id) return;
    stop(p);
    p->selected = session_id;
    p->pending = session_id != 0;
    if (p->pending && !p->running) start(p);
}

const char *picker_preview_title(picker_preview *p)
{
    return p ? p->title : NULL;
}

#define DECODE(type) \
    n2t_##type m; \
    if (n2t_decode_##type(&m, data, len) != (int)len) return -EPROTO

static int dispatch(picker_preview *p, n2t_header h, const uint8_t *data, size_t len)
{
    n2t_gui_renderer *r = p->scene;
    uint32_t id = h.target_id;
    switch (h.opcode) {
    case N2T_OP_SURFACE_CONFIGURE: {
        DECODE(surface_configure);
        if (!m.width || !m.height || m.width > 16384 || m.height > 16384 ||
            m.width * m.height > 24000000)
            return -E2BIG;
        if (!p->root) p->root = id;
        if (id == p->root && (p->width != (int)m.width || p->height != (int)m.height)) {
            if (p->image) SDL_DestroyTexture(p->image);
            p->image = NULL;
            p->width = m.width;
            p->height = m.height;
        }
        p->dirty = true;
        return n2t_gui_renderer_configure(r, id, m.width, m.height);
    }
    case N2T_OP_SURFACE_TITLE: {
        DECODE(surface_title);
        if (!p->root || id != p->root) return 0;
        if (p->title && strlen(p->title) == m.title.len &&
            !memcmp(p->title, m.title.data, m.title.len)) return 0;
        char *title = strndup(m.title.data, m.title.len);
        if (!title) return -ENOMEM;
        free(p->title);
        p->title = title;
        p->title_changed = true;
        return 0;
    }
    case N2T_OP_DRAW_LIST:
        return n2t_gui_renderer_stage_draw_list(r, id, data, len);
    case N2T_OP_RASTER_TILE: {
        DECODE(raster_tile);
        return n2t_gui_renderer_apply_raster_tile(r, id, h.flags, &m);
    }
    case N2T_OP_COMPOSE_EMBED: {
        DECODE(compose_embed);
        p->dirty = true;
        return n2t_gui_renderer_apply_compose_embed(r, id, &m);
    }
    case N2T_OP_COMPOSE_REMOVE: {
        DECODE(compose_remove);
        p->dirty = true;
        return n2t_gui_renderer_apply_compose_remove(r, id, &m);
    }
    case N2T_OP_FRAME_COMMIT: {
        DECODE(frame_commit);
        int rc = n2t_gui_renderer_commit_frame(r, id);
        p->dirty = true;
        return rc ? rc : n2t_client_frame_ack(p->client, id, m.sequence, 2);
    }
    case N2T_OP_SURFACE_DESTROY:
        p->dirty = true;
        return id == p->root ? -EPIPE : n2t_gui_renderer_remove_surface(r, id);
    case N2T_OP_ERROR:
        return -EPROTO;
    default:
        return 0;
    }
}

static int receive(picker_preview *p)
{
    for (int i = 0; i < 32; i++) {
        int rc = n2t_client_step(p->client, 0);
        if (rc < 0) return rc;
        if (!rc) break;
        n2t_header h;
        const uint8_t *data;
        size_t len;
        int fd;
        rc = n2t_client_poll_frame(p->client, &h, &data, &len, &fd);
        if (rc <= 0) return rc;
        if (fd >= 0) close(fd);
        rc = dispatch(p, h, data, len);
        if (rc) return rc;
    }
    int rc = n2t_client_flush(p->client, 0);
    return rc == -EAGAIN ? 0 : rc;
}

static void pump(picker_preview *p)
{
    if (p->running) {
        int state = atomic_load(&p->state);
        if (state == CLOSED) {
            pthread_join(p->worker, NULL);
            p->running = false;
        } else if (!p->stopping && state == READY) {
            if (!p->scene) p->scene = picker_renderer(p->renderer, p->cfg);
            if (!p->scene || receive(p)) stop(p);
        }
    }
    if (!p->running && p->pending) start(p);
    if (p->dirty) p->image_valid = false;
}

bool picker_preview_step(picker_preview *p)
{
    if (!p) return false;
    pump(p);
    bool dirty = p->dirty || p->title_changed;
    p->dirty = p->title_changed = false;
    return dirty;
}

void picker_preview_draw(picker_preview *p, SDL_Rect rect, SDL_Rect clip)
{
    SDL_Rect visible;
    if (!p || !SDL_GetRectIntersection(&rect, &clip, &visible)) return;
    /* A local replay can arrive while SDL is drawing the card labels. */
    if (!p->root) {
        pump(p);
        p->dirty = false;
        if (!p->root) return;
    }
    /* Draw in native scene coordinates into a bounded thumbnail target. */
    SDL_Renderer *r = p->renderer;
    if (!p->image) {
        float limit = SDL_min(1.0f, SDL_min(1280.0f / p->width, 800.0f / p->height));
        int w = SDL_max(1, (int)(p->width * limit));
        int h = SDL_max(1, (int)(p->height * limit));
        p->image = SDL_CreateTexture(r, SDL_PIXELFORMAT_RGBX8888, SDL_TEXTUREACCESS_TARGET, w, h);
        if (!p->image) return;
    }
    if (!p->image_valid) {
        SDL_Texture *saved = SDL_GetRenderTarget(r);
        if (!SDL_SetRenderTarget(r, p->image)) return;
        bool ok = SDL_SetRenderScale(r, (float)p->image->w / p->width,
                                    (float)p->image->h / p->height) &&
                  !n2t_gui_renderer_render_only(p->scene, p->root, p->width, p->height);
        if (!SDL_SetRenderTarget(r, saved) || !ok) return;
        p->image_valid = true;
    }
    float scale = SDL_min((float)rect.w / p->width, (float)rect.h / p->height);
    float w = p->width * scale, h = p->height * scale;
    /* Fit the full card, then crop from the edge facing the focus. */
    float w_show = SDL_min(w, visible.w), h_show = SDL_min(h, visible.h);
    SDL_FRect dst = {visible.x + (visible.w - w_show) / 2,
                     visible.y + (visible.h - h_show) / 2, w_show, h_show};
    SDL_FRect src = {0, 0, p->image->w * w_show / w, p->image->h * h_show / h};
    if (visible.x > rect.x) src.x = p->image->w - src.w;
    if (visible.y > rect.y) src.y = p->image->h - src.h;
    SDL_RenderTexture(r, p->image, &src, &dst);
}

void picker_preview_destroy(picker_preview *p)
{
    if (!p) return;
    stop(p);
    if (p->running) pthread_join(p->worker, NULL);
    n2t_gui_renderer_destroy(p->scene);
    free(p->uri);
    free(p);
}
