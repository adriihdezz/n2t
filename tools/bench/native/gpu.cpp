// Isolate one completed transfer between processes, without a display server.
#include "common.hpp"
#include <sys/mman.h>
extern "C" {
#include "n2t_transport.h"
}
#include <SDL3/SDL.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>

constexpr int w = 1920, h = 1080, warmup = 8, frames = warmup + 2 * 64;

static GLuint texture()
{
    GLuint t;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    return t;
}

static bool gpu_frame(int i)
{
    return i % 4 == 1 || i % 4 == 2;
}

int main()
try {
    deadline = now() + 60;
    n2t_transport *a, *b;
    require(!n2t_transport_socketpair(&a, &b), "socketpair failed");
    auto pixels = mmap(nullptr, w * h * 4, PROT_READ | PROT_WRITE, MAP_ANONYMOUS | MAP_SHARED, -1, 0);
    require(pixels != MAP_FAILED, "shared CPU buffer failed");
    auto producer = checked(fork());
    n2t_transport_destroy(producer ? b : a);
    auto link = producer ? a : b;
    int socket = n2t_transport_get_fd(link);
    // Private parent and child share an ABI. No public wire format.
    struct Layout {
        EGLuint64KHR modifier;
        EGLint format, pitch, offset;
    } layout{};
    int fd;

    checked(setenv("SDL_VIDEO_DRIVER", "offscreen", 1));
    if (!SDL_Init(SDL_INIT_VIDEO)) throw runtime_error(SDL_GetError());
    auto window = SDL_CreateWindow("transfer", w, h, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
    auto renderer = window ? SDL_CreateRenderer(window, "opengles2") : nullptr;
    if (!renderer || !SDL_FlushRenderer(renderer)) throw runtime_error(SDL_GetError());
    auto display = eglGetCurrentDisplay();
    const char *extensions = eglQueryString(display, EGL_EXTENSIONS);
    for (auto name : {"EGL_MESA_image_dma_buf_export", "EGL_EXT_image_dma_buf_import_modifiers"})
        require(extensions && strstr(extensions, name), string("missing ") + name);
    auto create = (PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    auto destroy = (PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    auto query = (PFNEGLEXPORTDMABUFIMAGEQUERYMESAPROC)eglGetProcAddress("eglExportDMABUFImageQueryMESA");
    auto share = (PFNEGLEXPORTDMABUFIMAGEMESAPROC)eglGetProcAddress("eglExportDMABUFImageMESA");
    auto bind_image = (PFNGLEGLIMAGETARGETTEXTURE2DOESPROC)eglGetProcAddress("glEGLImageTargetTexture2DOES");
    require(create && destroy && query && share && bind_image, "missing EGL image API");
    if (!producer) {
        GLuint fbo, source = texture();
        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, source, 0);
        require(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "no framebuffer");
        GLuint slot = texture();
        auto image = create(display, eglGetCurrentContext(), EGL_GL_TEXTURE_2D_KHR, (EGLClientBuffer)(uintptr_t)slot, nullptr);
        int planes;
        EGLuint64KHR mods[4]{};
        require(image && query(display, image, &layout.format, &planes, mods) && planes == 1 &&
                share(display, image, &fd, &layout.pitch, &layout.offset), "requires a single-plane export");
        layout.modifier = mods[0];
        send_all(socket, {(char *)&layout, sizeof layout});
        require(n2t_transport_send_fd(link, fd) == 1, "DMA-BUF send failed");
        close(fd);
        for (int i = 0; i < frames; ++i) {
            glClearColor(i / 255.f, 0, 1, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, 0, w / 2, h / 2);
            glClearColor(0, 1, i / 255.f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            glFinish();
            double begin = now();
            if (gpu_frame(i)) {
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
                glFinish();
            } else {
                glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            }
            require(!glGetError(), "capture failed");
            send_all(socket, {(char *)&begin, sizeof begin});
            require(exact(socket, 1)[0] == char(i), "slot released out of order");
        }
        destroy(display, image);
        n2t_transport_destroy(link);
        munmap(pixels, w * h * 4);
        SDL_Quit();
        return 0;
    }
    memcpy(&layout, exact(socket, sizeof layout).data(), sizeof layout);
    wait_io(socket, POLLIN, deadline);
    require(n2t_transport_recv_fd(link, &fd) == 1, "DMA-BUF receive failed");
    const EGLint attrs[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_LINUX_DRM_FOURCC_EXT, layout.format,
        EGL_DMA_BUF_PLANE0_FD_EXT, fd, EGL_DMA_BUF_PLANE0_OFFSET_EXT, layout.offset,
        EGL_DMA_BUF_PLANE0_PITCH_EXT, layout.pitch, EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGLint(layout.modifier),
        EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGLint(layout.modifier >> 32), EGL_NONE};
    auto image = create(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, attrs);
    close(fd);
    require(image, "DMA-BUF import failed");
    GLuint imported = texture();
    bind_image(GL_TEXTURE_2D, image);
    glBindTexture(GL_TEXTURE_2D, 0);
    require(!glGetError(), "texture binding failed");
    auto props = SDL_CreateProperties();
    if (!props || !SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_OPENGLES2_TEXTURE_NUMBER, imported) ||
        !SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_WIDTH_NUMBER, w) ||
        !SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_HEIGHT_NUMBER, h) ||
        !SDL_SetNumberProperty(props, SDL_PROP_TEXTURE_CREATE_FORMAT_NUMBER, SDL_PIXELFORMAT_RGBA32))
        throw runtime_error(SDL_GetError());
    auto wrapped = SDL_CreateTextureWithProperties(renderer, props);
    SDL_DestroyProperties(props);
    auto upload = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, h);
    require(wrapped && upload, SDL_GetError());
    J result = obj({{"renderer", (const char *)glGetString(GL_RENDERER)}, {"width", w}, {"height", h}});
    for (int i = 0; i < frames; ++i) {
        bool direct = gpu_frame(i);
        double begin;
        memcpy(&begin, exact(socket, sizeof begin).data(), sizeof begin);
        if (direct) {
            glBindTexture(GL_TEXTURE_2D, imported);
            // Rebind after the producer writes. A cached binding returned stale pixels on Mesa.
            bind_image(GL_TEXTURE_2D, image);
            glBindTexture(GL_TEXTURE_2D, 0);
        } else if (!SDL_UpdateTexture(upload, nullptr, pixels, w * 4)) {
            throw runtime_error(SDL_GetError());
        }
        if (!SDL_RenderTexture(renderer, direct ? wrapped : upload, nullptr, nullptr) ||
            !SDL_FlushRenderer(renderer)) throw runtime_error(SDL_GetError());
        glFinish();
        double elapsed = now() - begin;
        require(!glGetError(), "viewer GL error");
        if (i >= warmup) result[direct ? "gpu_us" : "cpu_us"].append(int(elapsed * 1e6 + .5));
        for (int corner : {0, 1}) {
            SDL_Rect rect{corner * (w - 1), corner * (h - 1), 1, 1};
            SDL_Surface *sample = SDL_RenderReadPixels(renderer, &rect);
            Uint8 r, g, b, a;
            require(sample && SDL_ReadSurfacePixel(sample, 0, 0, &r, &g, &b, &a), SDL_GetError());
            SDL_DestroySurface(sample);
            require(corner ? (r == i && !g && b == 255) : (!r && g == 255 && b == i), "stale or flipped frame");
        }
        char release = char(i);
        send_all(socket, {&release, 1});
    }
    int status;
    checked(waitpid(producer, &status, 0));
    require(!status, "producer failed");
    SDL_DestroyTexture(wrapped);
    SDL_DestroyTexture(upload);
    destroy(display, image);
    glDeleteTextures(1, &imported);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    n2t_transport_destroy(link);
    munmap(pixels, w * h * 4);
    SDL_Quit();
    cout << json(result);
    return 0;
} catch (const exception &e) {
    cerr << "gpu: " << e.what() << endl;
    return 1;
}
