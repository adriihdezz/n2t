#ifndef N2T_NVIM_UI_H
#define N2T_NVIM_UI_H
#include "msgpack.h"
#include "n2t_draw.h"

typedef struct n2t_nvim_ui n2t_nvim_ui;
n2t_nvim_ui *n2t_nvim_new(void);
void n2t_nvim_free(n2t_nvim_ui *);
const char *n2t_nvim_title(const n2t_nvim_ui *);
/* Apply one complete notification. Build after each message. Returns 1
 * for a flushed frame, 0 for no frame, or negative errno on failure. */
int n2t_nvim_redraw(n2t_nvim_ui *, n2t_mp message);
int n2t_nvim_build_draw_list(n2t_nvim_ui *, n2t_draw_builder *, bool full_redraw, uint16_t cell_w,
                             uint16_t cell_h);
/* Printable keys arrive separately as committed text. */
int n2t_nvim_key_to_vim_notation(const n2t_key_event *, char *out, size_t cap);
void n2t_nvim_text(mp_buf *, n2t_text_input);
void n2t_nvim_attach(mp_buf *, uint32_t cols, uint32_t rows);
void n2t_nvim_resize(mp_buf *, uint32_t cols, uint32_t rows);
int n2t_nvim_chdir(mp_buf *, n2t_bytes path);
void n2t_nvim_mouse(mp_buf *, const char *button, const char *action, uint16_t mods, uint32_t row,
                    uint32_t col);
#endif
