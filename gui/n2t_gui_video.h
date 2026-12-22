#pragma once
#include "n2t_video.h"
#include <SDL3/SDL.h>

static inline unsigned n2t_gui_video_formats(SDL_Renderer *sdl)
{
    const SDL_PixelFormat *formats = SDL_GetPointerProperty(SDL_GetRendererProperties(sdl),
                                                           SDL_PROP_RENDERER_TEXTURE_FORMATS_POINTER, NULL);
    unsigned mask = 0;
    for (; formats && *formats; ++formats) {
        if (*formats == SDL_PIXELFORMAT_NV12) mask |= N2T_VIDEO_NV12;
        if (*formats == SDL_PIXELFORMAT_IYUV) mask |= N2T_VIDEO_IYUV;
    }
    return mask;
}

static inline SDL_PixelFormat n2t_gui_video_format(unsigned format)
{
    if (format == N2T_VIDEO_NV12) return SDL_PIXELFORMAT_NV12;
    if (format == N2T_VIDEO_IYUV) return SDL_PIXELFORMAT_IYUV;
    return SDL_PIXELFORMAT_RGBA32;
}
