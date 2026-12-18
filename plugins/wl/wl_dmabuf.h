#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <wayland-server-core.h>

static inline bool extent(uint32_t w, uint32_t h) {
    return w && h && w <= 32767 && h <= 32767 && w * h <= 4096 * 4096;
}

typedef struct n2t_wl_dmabuf n2t_wl_dmabuf;

n2t_wl_dmabuf *n2t_wl_dmabuf_init(struct wl_display *display);
void n2t_wl_dmabuf_destroy(n2t_wl_dmabuf *ctx);
bool n2t_wl_dmabuf_is_buffer(struct wl_resource *buffer);
void n2t_wl_dmabuf_size(struct wl_resource *buffer, int *w, int *h);
typedef struct n2t_wl_buffer n2t_wl_buffer;
n2t_wl_buffer *n2t_wl_dmabuf_ref(struct wl_resource *buffer);
void n2t_wl_dmabuf_unref(n2t_wl_buffer *buffer);
int n2t_wl_dmabuf_read(n2t_wl_dmabuf *ctx, n2t_wl_buffer *buffer, int x, int y, int w, int h,
                       uint32_t *dst_rgba, int dst_stride_px, bool *opaque);
