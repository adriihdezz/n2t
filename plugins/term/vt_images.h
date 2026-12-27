#ifndef N2T_VT_IMAGES_H
#define N2T_VT_IMAGES_H

#include "vt_backend.h"
#include <ghostty/vt.h>

typedef struct {
    uint32_t bg;
    bool painted, covered, hidden;
} n2t_vt_image_cell;

int n2t_vt_image_backgrounds(n2t_vt *vt, n2t_vt_image_cell *layers, bool check);

int n2t_vt_images(n2t_vt *vt, GhosttyTerminal term, GhosttyRenderState state, uint32_t width,
                  uint32_t height, uint32_t cw, uint32_t ch, uint16_t pad_x, uint16_t pad_y,
                  uint32_t bg, uint8_t **pixels, n2t_vt_image_cell **layers);

#endif
