#ifndef N2T_PDF_CORE_H
#define N2T_PDF_CORE_H

#include "n2t_proto.h"
#include <cairo.h>
#include <glib.h>
#include <stdbool.h>

#define N2T_PDF_TILE 64
#define N2T_PDF_TILE_OVERHEAD 26

typedef struct n2t_pdf_document n2t_pdf_document;

/* Zero-initialize before use. The view owns its document and frame buffers. */
typedef struct {
    n2t_pdf_document *document;
    cairo_surface_t *raster;
    uint8_t *previous;
    uint32_t width, height;
    double center_x, center_y, zoom;
    bool fit, dirty, valid;
} n2t_pdf_view;

/* Replace the document on success, preserving the view position. */
int n2t_pdf_open(n2t_pdf_view *v, const char *path, GError **error);
int n2t_pdf_resize(n2t_pdf_view *v, uint32_t w, uint32_t h);
void n2t_pdf_free(n2t_pdf_view *v);
void n2t_pdf_fit(n2t_pdf_view *v);
void n2t_pdf_reset(n2t_pdf_view *v);
void n2t_pdf_zoom(n2t_pdf_view *v, double factor);
void n2t_pdf_scroll(n2t_pdf_view *v, double dx, double dy);

/* Tiles are packed RGBA8, fit max_payload_len uncompressed, and are borrowed during the callback.
 * The callback returns zero or a negative error. Render returns the dirty count or an error. */
typedef int (*n2t_pdf_emit)(void *, const n2t_raster_tile *);
int n2t_pdf_render(n2t_pdf_view *v, uint32_t max_payload_len, n2t_pdf_emit emit, void *ctx);

#endif
