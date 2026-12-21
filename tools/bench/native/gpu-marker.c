#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#ifdef PROBE
#include <dlfcn.h>
#include <stdatomic.h>

#ifdef FAULTS
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <string.h>
#include <sys/socket.h>

static EGLImageKHR create_image(EGLDisplay d, EGLContext ctx, EGLenum target,
                                EGLClientBuffer buffer, const EGLint *attrs)
{
    if (target == EGL_LINUX_DMA_BUF_EXT && !unlink("fail-import")) return EGL_NO_IMAGE_KHR;
    typeof(&eglGetProcAddress) next = dlsym(RTLD_NEXT, "eglGetProcAddress");
    PFNEGLCREATEIMAGEKHRPROC create = (PFNEGLCREATEIMAGEKHRPROC)next("eglCreateImageKHR");
    return create(d, ctx, target, buffer, attrs);
}

__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *name)
{
    typeof(&eglGetProcAddress) next = dlsym(RTLD_NEXT, "eglGetProcAddress");
    if (!strcmp(name, "eglCreateImageKHR"))
        return (__eglMustCastToProperFunctionPointerType)create_image;
    return next(name);
}

/* Lose one slot acknowledgement without blocking the viewer or closing the link. */
ssize_t send(int fd, const void *buf, size_t len, int flags)
{
    int type;
    socklen_t size = sizeof type;
    if (len == sizeof(Uint32) && flags == (MSG_DONTWAIT | MSG_NOSIGNAL) &&
        !getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &size) && type == SOCK_SEQPACKET &&
        !unlink("drop-release")) return len;
    typeof(&send) next = dlsym(RTLD_NEXT, "send");
    return next(fd, buf, len, flags);
}
#endif

#define KEY_INTERVAL_NS 250000000ULL
static Uint64 first_deadline;
static SDL_WindowID playback_window;
static int initial_red;
static _Atomic Uint64 pending;

static void push_key(SDL_WindowID window, SDL_Keycode key, SDL_Scancode scan, bool focus)
{
    SDL_Event e;
    SDL_zero(e);
    e.key.windowID = window;
    if (focus) {
        e.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        if (!SDL_PushEvent(&e)) exit(1);
    }
    e.type = SDL_EVENT_KEY_DOWN;
    e.key.key = key;
    e.key.scancode = scan;
    e.key.down = true;
    pending = SDL_GetTicksNS();
    if (!SDL_PushEvent(&e)) exit(1);
    e.type = SDL_EVENT_KEY_UP;
    e.key.down = false;
    if (!SDL_PushEvent(&e)) exit(1);
}

static int SDLCALL playback_keys(void *unused)
{
    (void)unused;
    bool red = initial_red;
    Uint64 deadline = first_deadline;
    for (int i = 0; i <= 22; i++, deadline += KEY_INTERVAL_NS) {
        Uint64 now;
        while ((now = SDL_GetTicksNS()) < deadline) SDL_DelayNS(deadline - now);
        if (pending || now >= deadline + KEY_INTERVAL_NS) {
            fprintf(stderr, "Missed playback key deadline or response at interval %d\n", i);
            exit(1);
        }
        if (i == 22) break; /* Allow one interval for the last response. */
        red = !red;
        push_key(playback_window, red ? SDLK_R : SDLK_G,
                 red ? SDL_SCANCODE_R : SDL_SCANCODE_G, false);
    }
    return 0;
}

static void frame(SDL_Renderer *renderer, int red, int blue, bool video)
{
    static int sent, expected;
    Uint64 now = SDL_GetTicksNS();
    bool keys = getenv("N2T_BENCH_KEYS") != NULL;
    if (video && keys) {
        static int responses, previous_red;
        if (!first_deadline) {
            first_deadline = now + 3000000000ULL;
            initial_red = previous_red = red;
            playback_window = SDL_GetWindowID(SDL_GetRenderWindow(renderer));
            printf("schedule %llu %llu\n", (unsigned long long)first_deadline, KEY_INTERVAL_NS);
            SDL_Thread *thread = SDL_CreateThread(playback_keys, "playback-keys", NULL);
            if (!thread) exit(1);
            SDL_DetachThread(thread);
        } else if (red != previous_red) {
            Uint64 key = pending;
            if (!key || key > now || now >= first_deadline + (responses + 1) * KEY_INTERVAL_NS) {
                fprintf(stderr, "Ambiguous or late playback response %d\n", responses + 1);
                exit(1);
            }
            pending = 0;
            previous_red = red;
            responses++;
            printf("key %llu %llu\n", (unsigned long long)key, (unsigned long long)now);
        }
    } else if (!video && pending && red == expected) {
        printf("key %llu %llu\n", (unsigned long long)pending, (unsigned long long)now);
        pending = 0;
    }
    printf("frame %llu %d %d\n", (unsigned long long)now, blue, red);
    fflush(stdout);
    if (video || !keys || pending || sent == 26) return;
    expected = 255 - red;
    push_key(SDL_GetWindowID(SDL_GetRenderWindow(renderer)), SDLK_F4, SDL_SCANCODE_F4, !sent);
    sent++;
}

/* Sample the rendered output before the offscreen backend can discard it. */
bool SDL_RenderPresent(SDL_Renderer *renderer)
{
    typeof(&SDL_RenderPresent) next = dlsym(RTLD_NEXT, "SDL_RenderPresent");
    int w, h;
    if (!next || !SDL_GetRenderOutputSize(renderer, &w, &h)) exit(1);
    Uint8 r[2], g[2], b[2], a;
    bool video = getenv("N2T_BENCH_PLAYBACK") != NULL;
    for (int i = 0; i < (video ? 1 : 2); i++) {
        SDL_Rect rect = {w / 2, video ? h / 2 : (i ? 3 * h / 4 : h / 4), 1, 1};
        SDL_Surface *s = SDL_RenderReadPixels(renderer, &rect);
        if (!s || !SDL_ReadSurfacePixel(s, 0, 0, r + i, g + i, b + i, &a)) exit(1);
        SDL_DestroySurface(s);
    }
    static int previous = -1;
    if (video && !((r[0] == 255 && !g[0]) || (g[0] == 255 && !r[0]))) return next(renderer);
    if (!video && (r[0] + r[1] != 255 || g[0] || g[1] != 255 || b[0] != b[1])) {
        if (previous >= 0) {
            fprintf(stderr, "Corrupt or flipped marker after frame %d\n", previous);
            exit(1);
        }
    } else if (previous != b[0]) {
        previous = b[0];
        frame(renderer, r[0], previous, video);
    }
    return next(renderer);
}
#else
int main(void)
{
    SDL_Window *w;
    SDL_Renderer *r;
    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("marker", 1920, 1080, SDL_WINDOW_BORDERLESS, &w, &r)) {
        fprintf(stderr, "%s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(r, 1);
    Uint8 frame = 0, red = 0;
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) return 0;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F4) red = 255 - red;
        }
        if (!access("hold", F_OK)) {
            SDL_Delay(10);
            continue;
        }
        frame++;
        SDL_FRect bottom = {0, 540, 1920, 540};
        if (!SDL_SetRenderDrawColor(r, red, 0, frame, 255) || !SDL_RenderClear(r) ||
            !SDL_SetRenderDrawColor(r, 255 - red, 255, frame, 255) || !SDL_RenderFillRect(r, &bottom) ||
            !SDL_RenderPresent(r)) return 1;
    }
}
#endif
