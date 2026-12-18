#ifndef N2T_PICKER_WINDOW_H
#define N2T_PICKER_WINDOW_H

#include "n2t_gui_config.h"
#include <SDL3/SDL.h>

typedef struct picker picker;
picker *picker_tab_create(SDL_Window *window, SDL_Renderer *renderer, const n2t_gui_config *cfg,
                          bool read_only, char *data, size_t size, const char *mode);
void picker_tab_destroy(picker *p);
int picker_tab_step(picker *p, bool *dirty);
int picker_tab_draw(picker *p, int width, int height);
bool picker_tab_choice(picker *p, const SDL_Event *e);
size_t picker_tab_event(picker *p, SDL_Event e, char *command, size_t size);

#endif
