#pragma once
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>

enum { W = 1920, H = 1080 };

static void check(bool ok)
{
    if (!ok) {
        fprintf(stderr, "game benchmark failed: %s\n", SDL_GetError());
        exit(1);
    }
}

static inline SDL_Surface *game_map(SDL_PixelFormat format)
{
    // Scroll a periodic textured height field. Copy the wraparound once.
    SDL_Surface *map = SDL_CreateSurface(W * 2, H, format);
    check(map && SDL_BYTESPERPIXEL(map->format) == 4);
    for (int y = 0; y < H; ++y) {
        Uint32 *row = (Uint32 *)((char *)map->pixels + y * map->pitch);
        for (int x = 0; x < W; ++x) {
            unsigned z = ((x * y >> 7) ^ (x + 3 * y) ^ (x >> 3)) & 255;
            row[x] = row[x + W] = SDL_MapSurfaceRGB(map, z, (z + y) & 255, (x + y) & 255);
        }
    }
    return map;
}

static inline void game_pan(SDL_Surface *map, SDL_Surface *screen, unsigned id)
{
    SDL_Rect src = {(id * 13) % W, 0, W, H};
    check(SDL_BlitSurface(map, &src, screen, NULL));
}
