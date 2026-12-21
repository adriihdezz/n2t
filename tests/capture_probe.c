#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>

/* Count calls in the producer only, before it execs Xvfb or the fixture app. */
static int counter;
__attribute__((constructor)) static void init(void) {
    counter = atoi(getenv("N2T_TEST_COUNTER"));
    unsetenv("LD_PRELOAD");
}

#ifdef PROBE_X11
#include <X11/Xlib.h>
#include <X11/extensions/XShm.h>

Bool XShmGetImage(Display *d, Drawable w, XImage *image, int x, int y, unsigned long mask) {
    typeof(&XShmGetImage) capture = dlsym(RTLD_NEXT, "XShmGetImage");
    write(counter, "S", 1);
    return capture(d, w, image, x, y, mask);
}

XImage *XGetImage(Display *d, Drawable w, int x, int y, unsigned width, unsigned height,
                  unsigned long mask, int format) {
    typeof(&XGetImage) capture = dlsym(RTLD_NEXT, "XGetImage");
    write(counter, "X", 1);
    return capture(d, w, x, y, width, height, mask, format);
}
#else
#include <wayland-server-core.h>

void wl_shm_buffer_begin_access(struct wl_shm_buffer *buffer) {
    typeof(&wl_shm_buffer_begin_access) access_buffer = dlsym(RTLD_NEXT, "wl_shm_buffer_begin_access");
    write(counter, "W", 1);
    access_buffer(buffer);
}

#ifdef N2T_WL_HAVE_DMABUF
#include <GLES2/gl2.h>

void glGenTextures(GLsizei count, GLuint *textures) {
    const char *fault = getenv("N2T_TEST_FAIL_TEXTURE");
    if (count == 1 && fault && !unlink(fault)) {
        *textures = 0;
        return;
    }
    typeof(&glGenTextures) generate = dlsym(RTLD_NEXT, "glGenTextures");
    generate(count, textures);
}

void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *pixels) {
    typeof(&glReadPixels) capture = dlsym(RTLD_NEXT, "glReadPixels");
    write(counter, "G", 1);
    const char *fault = getenv("N2T_TEST_FAIL_READ");
    if (fault && !unlink(fault)) w = -1; /* One GL_INVALID_VALUE without writing pixels. */
    capture(x, y, w, h, fmt, type, pixels);
}
#endif
#endif
