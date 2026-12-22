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

// Two complementary rows survive 4:2:0 and reject background or ambiguous samples.
enum { GAME_BITS = 21, GAME_BLOCK = 32 };
static inline void game_stamp(SDL_Surface *screen, unsigned tick, unsigned input)
{
    unsigned code = tick | (input << 16);
    for (int i = 0; i < GAME_BITS; ++i) {
        for (int row = 0; row < 2; ++row) {
            SDL_Rect block = {i * GAME_BLOCK, row * GAME_BLOCK, GAME_BLOCK, GAME_BLOCK};
            Uint8 v = ((code >> i) & 1) == (unsigned)row ? 0 : 255;
            check(SDL_FillSurfaceRect(screen, &block, SDL_MapSurfaceRGB(screen, v, v, v)));
        }
    }
}

static inline unsigned game_read(SDL_Surface *s, int top)
{
    unsigned code = 0;
    for (int i = 0; i < GAME_BITS; ++i) {
        Uint8 r, g, b, a;
        for (int row = 0; row < 2; ++row) {
            check(SDL_ReadSurfacePixel(s, i * GAME_BLOCK + 16, top + row * GAME_BLOCK + 16,
                                       &r, &g, &b, &a));
            bool white = r > 180 && g > 180 && b > 180;
            if (!white && (r >= 75 || g >= 75 || b >= 75)) return 0;
            if (!row) code |= (unsigned)white << i;
            else if (white == ((code >> i) & 1)) return 0;
        }
    }
    return (code & 65535) && (code >> 16) <= 20 ? code : 0;
}
