#ifdef PROBE
#define FAULTS
#include "gpu-marker.c"

static void visible(SDL_Window *window)
{
    printf("viewer %d\n", getpid());
    fflush(stdout);
    if (getenv("FIRST_RETURN"))
        push_key(SDL_GetWindowID(window), SDLK_RETURN, SDL_SCANCODE_RETURN, true);
}

bool SDL_CreateWindowAndRenderer(const char *title, int w, int h, SDL_WindowFlags flags,
                                 SDL_Window **window, SDL_Renderer **renderer)
{
    typeof(&SDL_CreateWindowAndRenderer) next = dlsym(RTLD_NEXT, "SDL_CreateWindowAndRenderer");
    if (!next(title, w, h, flags, window, renderer)) return false;
    /* Slow writer startup must not consume the wait for a target. */
    if (getenv("FIRST_RETURN")) SDL_Delay(1100);
    if (!(flags & SDL_WINDOW_HIDDEN)) visible(*window);
    return true;
}

bool SDL_ShowWindow(SDL_Window *window)
{
    typeof(&SDL_ShowWindow) next = dlsym(RTLD_NEXT, "SDL_ShowWindow");
    if (!next(window)) return false;
    visible(window);
    return true;
}
#else
#include <SDL3/SDL.h>
#include <stdio.h>
#include <unistd.h>

int main(void)
{
    SDL_Window *window;
    SDL_Renderer *renderer;
    if (!SDL_Init(SDL_INIT_VIDEO) ||
        !SDL_CreateWindowAndRenderer("draft", 1920, 1080, SDL_WINDOW_BORDERLESS,
                                     &window, &renderer)) return 1;
    SDL_SetRenderVSync(renderer, 1);
    FILE *events = fopen("events", "w");
    if (!events) return 1;
    Uint8 frame = 0, lines = 0;
    fprintf(events, "%d 0\n", getpid());
    fflush(events);
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) return 0;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_RETURN) {
                fprintf(events, "%d %d\n", getpid(), ++lines);
                fflush(events);
            }
        }
        // The red channel carries the unsaved line count, blue proves frame progress.
        SDL_FRect bottom = {0, 540, 1920, 540};
        if (!SDL_SetRenderDrawColor(renderer, lines, 0, ++frame, 255) ||
            !SDL_RenderClear(renderer) ||
            !SDL_SetRenderDrawColor(renderer, 255 - lines, 255, frame, 255) ||
            !SDL_RenderFillRect(renderer, &bottom) || !SDL_RenderPresent(renderer)) return 1;
    }
}
#endif
