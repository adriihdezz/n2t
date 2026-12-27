#ifndef N2T_VT_RENDER_H
#define N2T_VT_RENDER_H
#include "vt_backend.h"

void n2t_vt_set_origin(n2t_vt *vt, uint16_t x, uint16_t y);
void n2t_vt_invalidate_images(n2t_vt *vt);

/* A changed image plane returns 1. The caller owns any new RGBA pixels. */
int n2t_vt_update_images(n2t_vt *vt, uint32_t w, uint32_t h, uint16_t cw, uint16_t ch,
                         uint8_t **pixels);

int n2t_vt_update_blink(n2t_vt *vt, int64_t now, int64_t *deadline);

/* Return 1 when the surface needs a new clear, 0 if unchanged, or negative errno. */
int n2t_vt_background(n2t_vt *vt, uint32_t *background);

/* Complete snapshot after a clear. Plain blanks matching the clear are implicit. */
int n2t_vt_build_frame(n2t_vt *vt, n2t_draw_builder *builder, uint32_t clear_color,
                       uint32_t cell_w, uint32_t cell_h, uint32_t surface_w, uint32_t surface_h);

/* Foot colors for an inclusive range of viewport cells. */
int n2t_vt_build_selected_frame(n2t_vt *vt, n2t_draw_builder *builder, uint32_t clear_color,
                                uint32_t cell_w, uint32_t cell_h, uint32_t surface_w,
                                uint32_t surface_h, uint32_t first, uint32_t last,
                                uint32_t fg, uint32_t bg);
#endif
