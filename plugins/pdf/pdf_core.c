#include "pdf_core.h"
#include "../../gui/n2t_theme.h"
#include <errno.h>
#include <math.h>
#include <poppler.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PAGE_MARGIN 12.0

typedef struct {
    double width, height, top;
} page_geometry;

struct n2t_pdf_document {
    PopplerDocument *pdf;
    page_geometry *pages;
    int count;
    double width, height;
};

static void free_document(n2t_pdf_document *d)
{
    if (!d)
        return;
    g_object_unref(d->pdf);
    free(d->pages);
    free(d);
}

static int layout_pages(n2t_pdf_document *d)
{
    d->count = poppler_document_get_n_pages(d->pdf);
    if (d->count <= 0)
        return -EINVAL;
    d->pages = calloc((size_t)d->count, sizeof *d->pages);
    if (!d->pages)
        return -ENOMEM;
    d->height = PAGE_MARGIN;
    for (int i = 0; i < d->count; i++) {
        PopplerPage *page = poppler_document_get_page(d->pdf, i);
        if (!page)
            return -EINVAL;
        page_geometry *p = &d->pages[i];
        poppler_page_get_size(page, &p->width, &p->height);
        g_object_unref(page);
        if (!isfinite(p->width) || !isfinite(p->height) || p->width <= 0 || p->height <= 0)
            return -EINVAL;
        p->top = d->height;
        d->height += p->height + PAGE_MARGIN;
        d->width = fmax(d->width, p->width);
    }
    d->width += 2 * PAGE_MARGIN;
    return isfinite(d->height) ? 0 : -EINVAL;
}

static double clamp_center(double center, double extent, double half_view)
{
    if (extent / 2 <= half_view)
        return extent / 2;
    return fmax(half_view, fmin(center, extent - half_view));
}

static void move_to(n2t_pdf_view *v, double x, double y)
{
    const n2t_pdf_document *d = v->document;
    x = clamp_center(x, d->width, v->width / (2 * v->zoom));
    y = clamp_center(y, d->height, v->height / (2 * v->zoom));
    v->dirty |= x != v->center_x || y != v->center_y;
    v->center_x = x;
    v->center_y = y;
}

static double fit_scale(const n2t_pdf_view *v)
{
    const n2t_pdf_document *d = v->document;
    return fmin(v->width / d->width, v->height / (d->pages[0].height + 2 * PAGE_MARGIN));
}

static int decode(n2t_pdf_view *v, GBytes *bytes, GError **error)
{
    PopplerDocument *pdf = poppler_document_new_from_bytes(bytes, NULL, error);
    g_bytes_unref(bytes);
    if (!pdf)
        return -EINVAL;
    n2t_pdf_document *d = calloc(1, sizeof *d);
    if (!d) {
        g_object_unref(pdf);
        return -ENOMEM;
    }
    d->pdf = pdf;
    int rc = layout_pages(d);
    if (rc) {
        free_document(d);
        return rc;
    }
    if (!v->document) {
        v->fit = true;
        v->center_x = d->width / 2;
    }
    free_document(v->document);
    v->document = d;
    v->dirty = true;
    if (v->raster) {
        if (v->fit)
            v->zoom = fit_scale(v);
        move_to(v, v->center_x, v->center_y);
    }
    return 0;
}

int n2t_pdf_open(n2t_pdf_view *v, const char *path, GError **error)
{
    gchar *data;
    gsize length;
    if (!g_file_get_contents(path, &data, &length, error))
        return -EIO;
    return decode(v, g_bytes_new_take(data, length), error);
}

int n2t_pdf_open_fd(n2t_pdf_view *v, int fd, gsize length, GError **error)
{
    /* Poppler may read later pages after the file has changed in place. */
    void *data = g_try_malloc(length);
    if (!data && length)
        return -ENOMEM;
    gsize used = 0;
    while (used < length) {
        ssize_t n = read(fd, (char *)data + used, length - used);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            int rc = n ? -errno : -EIO;
            g_free(data);
            return rc;
        }
        used += n;
    }
    return decode(v, g_bytes_new_take(data, length), error);
}

int n2t_pdf_resize(n2t_pdf_view *v, uint32_t w, uint32_t h)
{
    if (!w || !h || w > 32767 || h > 32767 || (uint64_t)w * h > 4096u * 4096)
        return -EINVAL;
    if (w == v->width && h == v->height)
        return 0;
    cairo_surface_t *raster = cairo_image_surface_create(CAIRO_FORMAT_RGB24, w, h);
    cairo_status_t status = cairo_surface_status(raster);
    if (status != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(raster);
        return status == CAIRO_STATUS_NO_MEMORY ? -ENOMEM : -EIO;
    }
    uint8_t *previous = malloc((size_t)w * h * 4);
    if (!previous) {
        cairo_surface_destroy(raster);
        return -ENOMEM;
    }
    cairo_surface_destroy(v->raster);
    free(v->previous);
    v->raster = raster;
    v->previous = previous;
    v->width = w;
    v->height = h;
    v->dirty = true;
    v->valid = false;
    if (v->document) {
        if (v->fit)
            v->zoom = fit_scale(v);
        move_to(v, v->center_x, v->center_y);
    }
    return 0;
}

void n2t_pdf_free(n2t_pdf_view *v)
{
    free_document(v->document);
    cairo_surface_destroy(v->raster);
    free(v->previous);
    *v = (n2t_pdf_view){0};
}

static void set_zoom(n2t_pdf_view *v, double zoom, bool fit)
{
    v->fit = fit;
    v->dirty |= zoom != v->zoom;
    v->zoom = zoom;
    move_to(v, v->center_x, v->center_y);
}

void n2t_pdf_fit(n2t_pdf_view *v)
{
    if (v->document && v->raster)
        set_zoom(v, fit_scale(v), true);
}

void n2t_pdf_reset(n2t_pdf_view *v)
{
    if (v->document && v->raster)
        set_zoom(v, 1, false);
}

void n2t_pdf_zoom(n2t_pdf_view *v, double factor)
{
    if (!v->document || !v->raster || !isfinite(factor) || factor <= 0 || factor == 1)
        return;
    double min = fmin(fit_scale(v), 1.0 / 64);
    double max = fmax(fit_scale(v), 64);
    set_zoom(v, fmax(min, fmin(max, v->zoom * factor)), false);
}

void n2t_pdf_scroll(n2t_pdf_view *v, double dx, double dy)
{
    if (v->document && v->raster && isfinite(dx) && isfinite(dy))
        move_to(v, v->center_x + dx / v->zoom, v->center_y + dy / v->zoom);
}

static int first_visible_page(const n2t_pdf_document *d, double top)
{
    int lo = 0, hi = d->count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        const page_geometry *p = &d->pages[mid];
        if (p->top + p->height <= top)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int paint(n2t_pdf_view *v)
{
    const n2t_pdf_document *d = v->document;
    cairo_t *cr = cairo_create(v->raster);
    uint32_t bg = n2t_theme_env().bg;
    cairo_set_source_rgb(cr, n2t_rgba_r(bg) / 255.0, n2t_rgba_g(bg) / 255.0,
                         n2t_rgba_b(bg) / 255.0);
    cairo_paint(cr);
    double half_height = v->height / (2 * v->zoom);
    double top = v->center_y - half_height;
    double bottom = v->center_y + half_height;
    cairo_translate(cr, v->width / 2.0, v->height / 2.0);
    cairo_scale(cr, v->zoom, v->zoom);
    cairo_translate(cr, -v->center_x, -v->center_y);
    for (int i = first_visible_page(d, top); i < d->count && d->pages[i].top < bottom; i++) {
        const page_geometry *p = &d->pages[i];
        PopplerPage *page = poppler_document_get_page(d->pdf, i);
        if (!page) {
            cairo_destroy(cr);
            return -EIO;
        }
        cairo_save(cr);
        cairo_translate(cr, (d->width - p->width) / 2, p->top);
        cairo_rectangle(cr, 0, 0, p->width, p->height);
        cairo_clip(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_paint(cr);
        poppler_page_render(page, cr);
        cairo_restore(cr);
        g_object_unref(page);
    }
    cairo_status_t status = cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_flush(v->raster);
    if (status == CAIRO_STATUS_SUCCESS)
        status = cairo_surface_status(v->raster);
    if (status == CAIRO_STATUS_SUCCESS)
        return 0;
    return status == CAIRO_STATUS_NO_MEMORY ? -ENOMEM : -EIO;
}

int n2t_pdf_render(n2t_pdf_view *v, uint32_t max_payload_len, n2t_pdf_emit emit, void *ctx)
{
    if (!v->document || !v->raster || !emit)
        return -EINVAL;
    if (max_payload_len < N2T_PDF_TILE_OVERHEAD + 4)
        return -EMSGSIZE;
    if (!v->dirty)
        return 0;
    /* Fit whole rows when possible; smaller budgets also split rows horizontally. */
    uint32_t max_pixels = (max_payload_len - N2T_PDF_TILE_OVERHEAD) / 4;
    uint32_t tile_width = MIN(MIN(v->width, N2T_PDF_TILE), max_pixels);
    uint32_t tile_height = MIN(N2T_PDF_TILE, max_pixels / tile_width);
    int rc = paint(v);
    if (rc)
        return rc;
    const uint8_t *pixels = cairo_image_surface_get_data(v->raster);
    int stride = cairo_image_surface_get_stride(v->raster);
    uint8_t tile[4 * N2T_PDF_TILE * N2T_PDF_TILE];
    int count = 0;
    for (uint32_t y = 0; y < v->height; y += tile_height) {
        uint32_t th = MIN(v->height - y, tile_height);
        for (uint32_t x = 0; x < v->width; x += tile_width) {
            uint32_t tw = MIN(v->width - x, tile_width);
            bool dirty = !v->valid;
            for (uint32_t j = 0; j < th; j++) {
                const uint8_t *src = pixels + (size_t)(y + j) * stride + 4 * x;
                uint8_t *row = tile + 4 * j * tw;
                for (uint32_t i = 0; i < tw; i++) {
                    /* Cairo RGB24 stores native-endian 0x00RRGGBB in 32 bits. */
                    uint32_t rgb;
                    memcpy(&rgb, src + 4 * i, sizeof rgb);
                    row[4 * i] = (uint8_t)(rgb >> 16);
                    row[4 * i + 1] = (uint8_t)(rgb >> 8);
                    row[4 * i + 2] = (uint8_t)rgb;
                    row[4 * i + 3] = 255;
                }
                uint8_t *old = v->previous + 4 * ((size_t)(y + j) * v->width + x);
                if (!v->valid || memcmp(old, row, 4 * tw)) {
                    memcpy(old, row, 4 * tw);
                    dirty = true;
                }
            }
            if (!dirty)
                continue;
            n2t_raster_tile t = {x, y, tw, th, N2T_PIXEL_FORMAT_RGBA8, 4 * tw, {tile, 4 * tw * th}};
            rc = emit(ctx, &t);
            if (rc) {
                v->valid = false;
                return rc;
            }
            count++;
        }
    }
    v->valid = true;
    v->dirty = false;
    return count;
}
