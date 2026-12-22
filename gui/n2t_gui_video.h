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

static inline SDL_Colorspace n2t_gui_video_colorspace(unsigned colorspace)
{
    switch (colorspace) {
    case N2T_VIDEO_BT709_LIMITED: return SDL_COLORSPACE_BT709_LIMITED;
    case N2T_VIDEO_BT601_FULL: return SDL_COLORSPACE_BT601_FULL;
    case N2T_VIDEO_BT709_FULL: return SDL_COLORSPACE_BT709_FULL;
    default: return SDL_COLORSPACE_BT601_LIMITED;
    }
}

static inline SDL_Texture *n2t_gui_video_texture(SDL_Renderer *sdl, SDL_PixelFormat format,
                                                 SDL_Colorspace colorspace, int w, int h)
{
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props) return NULL;
    SDL_Texture *texture = NULL;
    if (SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_COLORSPACE_NUMBER, colorspace) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, format) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_ACCESS_NUMBER, SDL_TEXTUREACCESS_STREAMING) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w) &&
        SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h))
        texture = SDL_CreateTextureWithProperties(sdl, props);
    SDL_DestroyProperties(props);
    return texture;
}
