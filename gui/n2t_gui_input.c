#include "n2t_gui_input.h"
#include "n2t_paste.h"

#include <math.h>
#include <string.h>

bool n2t_gui_clipboard_reply(n2t_gui_clipboard *clip, bool focused)
{
    /* GET replies (including errors) are ordered but have no request ID. */
    if (!clip->outstanding) return false;
    --clip->outstanding;
    return focused && !clip->outstanding && clip->requested == clip->generation;
}

bool n2t_gui_take_paste(n2t_gui_clipboard *clip, uint64_t gesture, const char *text,
                        uint32_t limit, bool desktop, n2t_gui_mapped_event *out)
{
    if (!gesture || gesture != clip->generation) return false;
    ++clip->generation;
    size_t overhead = desktop ? 26 : 4;
    if (!text || limit <= overhead) return false;
    size_t max = SDL_min(limit, N2T_MAX_PAYLOAD_LEN) - overhead;
    size_t len = SDL_strnlen(text, max + 1);
    if (len > max || !n2t_paste_valid(text, len)) return false;
    *out = (n2t_gui_mapped_event){.opcode = N2T_OP_TEXT_INPUT, .text = {{text, len}}};
    return true;
}

bool n2t_gui_canvas_event(n2t_gui_mapped_event *e, SDL_Rect rect, int canvas_w, int canvas_h)
{
    bool wheel = e->opcode == N2T_OP_SCROLL_EVENT;
    if (!wheel && e->opcode != N2T_OP_POINTER_EVENT) return true;
    if (rect.w <= 0 || rect.h <= 0 || canvas_w <= 0 || canvas_h <= 0) return false;
    float *x = wheel ? &e->scroll_x : &e->pointer.x;
    float *y = wheel ? &e->scroll_y : &e->pointer.y;
    if (!isfinite(*x) || !isfinite(*y)) return false;
    float u = *x - rect.x, v = *y - rect.y;
    e->outside_canvas = u < 0 || u >= rect.w || v < 0 || v >= rect.h;
    if (e->outside_canvas) {
        if (wheel) return false;
        /* Only the selection owner can interpret a leave as continued dragging. */
        if (e->left_drag) {
            e->pointer.action = N2T_POINTER_ACTION_LEAVE;
            e->pointer.button = 0;
        } else if (e->pointer.action != N2T_POINTER_ACTION_RELEASE &&
                   e->pointer.action != N2T_POINTER_ACTION_LEAVE) return false;
    }
    *x = SDL_clamp((double)u * canvas_w / rect.w, 0, nextafterf(canvas_w, 0));
    *y = SDL_clamp((double)v * canvas_h / rect.h, 0, nextafterf(canvas_h, 0));
    return true;
}

bool n2t_gui_viewer_event(n2t_gui_mapped_event *e, SDL_Rect content, int canvas_w, int canvas_h)
{
    if (!canvas_w && !canvas_h)
        return n2t_gui_canvas_event(e, content, content.w, content.h);
    SDL_Rect rect = n2t_gui_fit_canvas(content.w, content.h, canvas_w, canvas_h);
    rect.y += content.y;
    return n2t_gui_canvas_event(e, rect, canvas_w, canvas_h);
}

bool n2t_gui_mouse_hidden(bool hidden, const SDL_Event *event, bool enabled)
{
    if (!enabled) return false;
    switch (event->type) {
    case SDL_EVENT_TEXT_INPUT:
        return hidden || (event->text.text && *event->text.text);
    case SDL_EVENT_KEY_DOWN:
        return hidden || (event->key.scancode != SDL_SCANCODE_UNKNOWN &&
                          (event->key.scancode < SDL_SCANCODE_LCTRL ||
                           event->key.scancode > SDL_SCANCODE_RGUI));
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        return false;
    default:
        return hidden;
    }
}

uint16_t n2t_gui_map_mods(SDL_Keymod sdl_mods)
{
    uint16_t mods = 0;
    if (sdl_mods & SDL_KMOD_SHIFT) mods |= N2T_MOD_SHIFT;
    if (sdl_mods & SDL_KMOD_CTRL) mods |= N2T_MOD_CTRL;
    if (sdl_mods & SDL_KMOD_ALT) mods |= N2T_MOD_ALT;
    if (sdl_mods & SDL_KMOD_GUI) mods |= N2T_MOD_SUPER;
    return mods;
}

static uint32_t pixel_size(Sint32 size, float scale)
{
    if (size <= 0) return 0;
    double pixels = (double)size * scale + 0.5;
    return pixels >= UINT32_MAX ? UINT32_MAX : (uint32_t)pixels;
}

bool n2t_gui_translate_event(const SDL_Event *ev, float content_scale,
                             float *wayland_pinch, n2t_gui_mapped_event *out)
{
    if (!out) return false;
    *out = (n2t_gui_mapped_event){0};
    if (!ev) return false;
    out->timestamp = ev->common.timestamp;
    if (!isfinite(content_scale) || content_scale <= 0) content_scale = 1;

    switch (ev->type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        out->opcode = N2T_OP_KEY_EVENT;
        out->keysym = ev->key.key;
        out->scancode = ev->key.scancode;
        /* SDL keyboard scancodes follow the USB HID keyboard page. */
        out->key.hid_usage = ev->key.scancode;
        out->key.modifiers = n2t_gui_map_mods(ev->key.mod);
        out->key.action = ev->type == SDL_EVENT_KEY_UP ? N2T_KEY_ACTION_RELEASE :
                          ev->key.repeat ? N2T_KEY_ACTION_REPEAT : N2T_KEY_ACTION_PRESS;
        if (ev->type == SDL_EVENT_KEY_DOWN && out->scancode == SDL_SCANCODE_V &&
            out->key.modifiers == (N2T_MOD_CTRL | N2T_MOD_SHIFT)) {
            if (ev->key.repeat) return false;
            out->paste = true;
        }
        break;
    case SDL_EVENT_TEXT_INPUT: {
        if (!ev->text.text) return false;
        size_t len = SDL_strnlen(ev->text.text, N2T_PASTE_MAX + 1);
        if (len && !n2t_paste_valid(ev->text.text, len)) return false;
        out->opcode = N2T_OP_TEXT_INPUT;
        out->text.text = (n2t_string){ ev->text.text, (uint32_t)len };
        break;
    }
    case SDL_EVENT_TEXT_EDITING: {
        if (!ev->edit.text) return false;
        size_t len = SDL_strnlen(ev->edit.text, N2T_MAX_PAYLOAD_LEN - 33);
        if (len > N2T_MAX_PAYLOAD_LEN - 34 ||
            !n2t_valid_text((n2t_string){ev->edit.text, len})) return false;
        size_t chars = SDL_utf8strlen(ev->edit.text);
        uint32_t start = SDL_max(0, ev->edit.start), length = SDL_max(0, ev->edit.length);
        if (start > chars || length > chars - start) return false;
        out->opcode = N2T_OP_TEXT_EDITING;
        out->editing = (n2t_text_editing){{ev->edit.text, len}, start, length};
        break;
    }
    case SDL_EVENT_MOUSE_MOTION:
        out->opcode = N2T_OP_POINTER_EVENT;
        out->pointer.action = N2T_POINTER_ACTION_MOVE;
        /* Use the state at motion time, even if a release is already queued.
         * The protocol carries one button. Terminals use 4 and 5 for wheels. */
        if (ev->motion.state & SDL_BUTTON_LMASK) out->pointer.button = SDL_BUTTON_LEFT;
        else if (ev->motion.state & SDL_BUTTON_MMASK) out->pointer.button = SDL_BUTTON_MIDDLE;
        else if (ev->motion.state & SDL_BUTTON_RMASK) out->pointer.button = SDL_BUTTON_RIGHT;
        out->pointer.x = ev->motion.x * content_scale;
        out->pointer.y = ev->motion.y * content_scale;
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        out->opcode = N2T_OP_POINTER_EVENT;
        out->pointer.action = ev->type == SDL_EVENT_MOUSE_BUTTON_DOWN
                            ? N2T_POINTER_ACTION_PRESS : N2T_POINTER_ACTION_RELEASE;
        out->pointer.button = ev->button.button;
        out->pointer.x = ev->button.x * content_scale;
        out->pointer.y = ev->button.y * content_scale;
        break;
    case SDL_EVENT_WINDOW_MOUSE_ENTER:
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        out->opcode = N2T_OP_POINTER_EVENT;
        out->pointer.action = ev->type == SDL_EVENT_WINDOW_MOUSE_ENTER
                            ? N2T_POINTER_ACTION_ENTER : N2T_POINTER_ACTION_LEAVE;
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        float sign = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1;
        out->opcode = N2T_OP_SCROLL_EVENT;
        out->scroll.dx = sign * ev->wheel.x;
        out->scroll.dy = sign * ev->wheel.y;
        out->scroll_x = ev->wheel.mouse_x * content_scale;
        out->scroll_y = ev->wheel.mouse_y * content_scale;
        break;
    }
#if SDL_VERSION_ATLEAST(3, 4, 0)
    case SDL_EVENT_PINCH_BEGIN:
    case SDL_EVENT_PINCH_END: {
        bool begin = ev->type == SDL_EVENT_PINCH_BEGIN;
        if (wayland_pinch) {
            if (!begin && !*wayland_pinch) return false;
            *wayland_pinch = begin ? 1 : 0;
        }
        out->opcode = N2T_OP_SCROLL_EVENT;
        out->scroll.modifiers = N2T_MOD_CTRL | (begin ? N2T_SCROLL_PINCH_BEGIN : N2T_SCROLL_PINCH_END);
        break;
    }
    case SDL_EVENT_PINCH_UPDATE: {
        float scale = ev->pinch.scale;
        if (!isfinite(scale) || scale <= 0) return false;
        /* SDL 3.4 Wayland forwards absolute scale since gesture begin. */
        float previous = wayland_pinch ? *wayland_pinch : 1;
        if (!previous || scale == previous) return false;
        if (wayland_pinch) *wayland_pinch = scale;
        out->opcode = N2T_OP_SCROLL_EVENT;
        out->scroll.dy = wayland_pinch ? log((double)scale / previous) / log(1.15)
                                       : logf(scale) / logf(1.15f);
        out->scroll.modifiers = N2T_MOD_CTRL | N2T_SCROLL_PINCH_UPDATE;
        break;
    }
#endif
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED: {
        float factor = ev->type == SDL_EVENT_WINDOW_RESIZED ? content_scale : 1;
        out->opcode = N2T_OP_RESIZE_EVENT;
        out->resize.width = pixel_size(ev->window.data1, factor);
        out->resize.height = pixel_size(ev->window.data2, factor);
        out->resize.scale = content_scale;
        break;
    }
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (wayland_pinch && ev->type == SDL_EVENT_WINDOW_FOCUS_LOST) *wayland_pinch = 0;
        out->opcode = N2T_OP_FOCUS_EVENT;
        out->focus.focused = ev->type == SDL_EVENT_WINDOW_FOCUS_GAINED;
        break;
    case SDL_EVENT_CLIPBOARD_UPDATE:
        out->clipboard_sync = true;
        break;
    case SDL_EVENT_QUIT:
        out->quit = true;
        break;
    default:
        return false;
    }
    return true;
}
