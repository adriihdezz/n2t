#include "display.hpp"
#include <X11/Xutil.h>
#include <cctype>
#include <sys/socket.h>

namespace smoke
{
Display *display;
void open_display()
{
    // A marker alone could name a desktop. Check the actual server before injecting input.
    CHECK(getenv("N2T_TEST_DISPLAY") && getenv("DISPLAY") &&
          string(getenv("N2T_TEST_DISPLAY")) == getenv("DISPLAY"));
    display = XOpenDisplay(nullptr);
    CHECK(display);
    ucred peer{};
    socklen_t len = sizeof(peer);
    CHECK(getsockopt(ConnectionNumber(display), SOL_SOCKET, SO_PEERCRED, &peer, &len) == 0);
    CHECK(peer.uid == getuid() && trim(read_file("/proc/" + to_string(peer.pid) + "/comm")) == "Xvfb");
}
void key(KeySym symbol, bool down)
{
    auto code = XKeysymToKeycode(display, symbol);
    CHECK(code && XTestFakeKeyEvent(display, code, down, 0));
    XSync(display, False);
    sleep_for(40ms);
}
void tap(KeySym symbol)
{
    key(symbol);
    key(symbol, false);
}
void type(const string &text)
{
    for (char c : text)
        tap(c);
}
void ctrl(KeySym symbol)
{
    key(XK_Control_L);
    tap(symbol);
    key(XK_Control_L, false);
}
void shortcut(KeySym symbol, char prefix)
{
    ctrl(prefix);
    bool upper = symbol >= XK_A && symbol <= XK_Z;
    bool shift = upper || symbol == XK_ISO_Left_Tab;
    if (shift)
        key(XK_Shift_L);
    if (symbol == XK_ISO_Left_Tab)
        symbol = XK_Tab;
    tap(upper ? tolower(symbol) : symbol);
    if (shift)
        key(XK_Shift_L, false);
}
Windows windows(std::map<Window, string> *titles)
{
    Window root, parent, *children = nullptr;
    unsigned count = 0;
    Windows result;
    // Keep windows alive between querying the tree and checking their attributes.
    XGrabServer(display);
    auto ok = XQueryTree(display, DefaultRootWindow(display), &root, &parent, &children, &count);
    for (unsigned i = 0; i < count; i++) {
        XWindowAttributes attr{};
        if (!XGetWindowAttributes(display, children[i], &attr) || attr.map_state != IsViewable ||
            attr.c_class != InputOutput || attr.override_redirect)
            continue;
        result.push_back(children[i]);
        char *name = nullptr;
        if (titles && XFetchName(display, children[i], &name) && name) {
            (*titles)[children[i]] = name;
            XFree(name);
        }
    }
    XFree(children);
    XUngrabServer(display);
    XFlush(display);
    CHECK(ok);
    return result;
}
Window only_window()
{
    auto w = windows();
    CHECK(w.size() == 1);
    return w.front();
}
Window new_window(const Windows &before)
{
    auto w = windows();
    for (auto id : before)
        w.erase(std::remove(w.begin(), w.end(), id), w.end());
    CHECK(w.size() == 1);
    return w.front();
}
void focus(Window window)
{
    XSetInputFocus(display, window, RevertToPointerRoot, CurrentTime);
    XSync(display, False);
}
XEvent wm_request(Window window, const string &protocol)
{
    XEvent event{};
    auto &m = event.xclient;
    m.type = ClientMessage;
    m.display = display;
    m.window = window;
    m.format = 32;
    m.message_type = XInternAtom(display, "WM_PROTOCOLS", False);
    m.data.l[0] = XInternAtom(display, protocol.c_str(), False);
    if (protocol == "_NET_WM_PING") {
        m.data.l[1] = 12345;
        m.data.l[2] = window;
    }
    CHECK(XSendEvent(display, window, False, 0, &event));
    XSync(display, False);
    return event;
}
Image capture(Window window, int x, int y, int width, int height)
{
    if (!window) {
        window = DefaultRootWindow(display);
        width = DisplayWidth(display, DefaultScreen(display));
        height = DisplayHeight(display, DefaultScreen(display));
    }
    auto image = XGetImage(display, window, x, y, width, height, AllPlanes, ZPixmap);
    CHECK(image);
    Image rgb(width * height);
    for (int row = 0; row < height; row++)
        for (int col = 0; col < width; col++)
            rgb[row * width + col] = XGetPixel(image, col, row) & 0xffffff;
    XDestroyImage(image);
    return rgb;
}
int pixels(unsigned color)
{
    auto rgb = capture();
    return std::count(rgb.begin(), rgb.end(), color);
}
bool picker_selected()
{
    // Inactive tabs use the same background as a selected picker row.
    auto image = capture();
    return std::count(image.begin(), image.end() - 37 * DisplayWidth(display, DefaultScreen(display)),
                      selection) > 1000;
}
} // namespace smoke
