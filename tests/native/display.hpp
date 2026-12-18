#pragma once
#include "smoke.hpp"
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>

namespace smoke
{
extern Display *display;
using Windows = vector<Window>;
constexpr int green = 0x00ff00, orange = 0xff8000, selection = 0x1d2021;
constexpr unsigned overview_accent = 0xdf91ac;
void key(KeySym symbol, bool down = true);
void tap(KeySym symbol);
void type(const string &text);
void ctrl(KeySym symbol);
void shortcut(KeySym symbol, char prefix = ' ');
Windows windows(std::map<Window, string> *titles = nullptr);
Window only_window();
Window new_window(const Windows &before);
void focus(Window window);
XEvent wm_request(Window window, const string &protocol = "WM_DELETE_WINDOW");
using Image = vector<unsigned>;
Image capture(Window window = 0, int x = 0, int y = 0, int width = 0, int height = 0);
int pixels(unsigned color);
bool picker_selected();
} // namespace smoke
