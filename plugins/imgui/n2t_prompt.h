#ifndef N2T_PROMPT_H
#define N2T_PROMPT_H

#include "n2t_draw.h"

typedef struct {
    char value[4096];
} n2t_prompt;

enum { N2T_PROMPT_REDRAW = 1, N2T_PROMPT_SUBMIT, N2T_PROMPT_CANCEL };

/* Zero-initialize once. Returns an action, zero for ignored events or negative errno. */
int n2t_prompt_event(n2t_prompt *p, n2t_header h, const uint8_t *data, size_t len);
int n2t_prompt_draw(const n2t_prompt *p, n2t_draw_builder *draw, uint32_t width,
                    uint32_t height, const char *label, const char *error);

#endif
