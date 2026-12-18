#ifndef PICKER_PREVIEW_H
#define PICKER_PREVIEW_H

#include "n2t_gui_config.h"
#include "n2t_gui_render.h"
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct picker_preview picker_preview;

n2t_gui_renderer *picker_renderer(SDL_Renderer *renderer, const n2t_gui_config *cfg);

/* Main thread only. The renderer and optional embedded GUI config are
 * borrowed for the preview lifetime. Select zero to disconnect. */
picker_preview *picker_preview_create(SDL_Renderer *renderer, const char *uri,
                                      const n2t_gui_config *cfg);
void picker_preview_select(picker_preview *p, uint32_t session_id);
bool picker_preview_step(picker_preview *p);
/* Borrowed until the next step, selection change or destroy. NULL if unknown. */
const char *picker_preview_title(picker_preview *p);
void picker_preview_draw(picker_preview *p, SDL_Rect rect, SDL_Rect clip);
void picker_preview_destroy(picker_preview *p);

#endif
