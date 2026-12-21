#pragma once
#include <SDL3/SDL.h>

void source_open(const char *socket);
void source_key(unsigned key);
unsigned source_frame(SDL_Surface *screen);
