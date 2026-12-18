#include "window.h"
#include "n2t_utf8.h"
#include "n2t_gui_render.h"
#include "picker_ui.h"
#include "preview.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    row *member;
    picker_preview *view;
} preview_slot;

struct picker {
    SDL_Window *window;
    SDL_Renderer *renderer;
    n2t_gui_renderer *gui;
    preview_slot previews[OVERVIEW_CARDS];
    Uint64 preview_tick, startup_until;
    const char *uri;
    const n2t_gui_config *cfg;
    uintptr_t request;
    picker_ui ui;
};
static SDL_Rect as_sdl(box_rect b)
{
    return (SDL_Rect){b.x, b.y, b.w, b.h};
}
static int update_title(row *r, const char *title)
{
    if (!title) return 0;
    const char *name = r->value[LABEL];
    char short_title[1025];
    size_t used = picker_title_bytes(title, sizeof short_title - 1);
    memcpy(short_title, title, used);
    short_title[used] = 0;
    /* The snapshot may already include the live title. */
    char suffix[sizeof short_title + sizeof "  ·  "];
    snprintf(suffix, sizeof suffix, "  ·  %s", short_title);
    size_t n = strlen(name), len = strlen(suffix);
    if (!*short_title || !strcmp(short_title, name) ||
        (n >= len && !strcmp(name + n - len, suffix)))
        suffix[0] = 0;
    if (!strcmp(r->caption ? r->caption + n : "", suffix)) return 0;
    char *caption = NULL;
    if (*suffix && !(caption = malloc(n + len + 1))) return -ENOMEM;
    if (caption) sprintf(caption, "%s%s", name, suffix);
    free(r->caption);
    r->caption = caption;
    return 1;
}

static void sync_previews(picker *p)
{
    bool kept[OVERVIEW_CARDS] = {0};
    for (size_t i = 0; i < OVERVIEW_CARDS; ++i) {
        preview_slot *slot = p->previews + i;
        if (!slot->member) continue;
        size_t j = 0;
        for (; j < p->ui.card_count; ++j) {
            card *c = p->ui.cards + j;
            if (c->frame.w <= 0 || c->frame.h <= 0 || c->member != slot->member) continue;
            kept[j] = true;
            break;
        }
        if (j == p->ui.card_count) {
            slot->member = NULL;
            picker_preview_select(slot->view, 0);
        }
    }
    size_t i = 0;
    for (size_t j = 0; j < p->ui.card_count; ++j) {
        card *c = p->ui.cards + j;
        if (kept[j] || c->frame.w <= 0 || c->frame.h <= 0) continue;
        while (p->previews[i].member) ++i;
        preview_slot *slot = p->previews + i++;
        if (!slot->view) slot->view = picker_preview_create(p->renderer, p->uri, p->cfg);
        slot->member = c->member;
        p->preview_tick = 0;
        p->startup_until = SDL_GetTicks() + 100;
        picker_preview_select(slot->view, strtoul(c->member->value[KEY], NULL, 10));
    }
}

int picker_tab_draw(picker *p, int w, int h)
{
    int cols = n2t_grid_cols(p->ui.grid, w), rows = n2t_grid_rows(p->ui.grid, h);
    /* Preview commits don't change the controls. Reuse their applied draw list. */
    if (p->ui.changed || cols != p->ui.width || rows != p->ui.height) {
        n2t_bytes data;
        int rc = picker_layout(&p->ui, cols, rows);
        box_rect caret = p->ui.caret;
        float scale = SDL_GetWindowPixelDensity(p->window);
        if (caret.h && scale > 0) {
            SDL_Rect area = {caret.x / scale, caret.y / scale, 1, caret.h / scale};
            SDL_SetTextInputArea(p->window, &area, 0);
        }
        if (!rc) rc = n2t_draw_builder_finish(&p->ui.draw, &data);
        if (!rc) rc = n2t_gui_renderer_apply_draw_list(p->gui, 1, data.data, data.len);
        if (rc) return rc;
        p->ui.changed = false;
        if (p->ui.overview && !p->ui.confirm && !p->ui.renaming) sync_previews(p);
    }
    int rc = n2t_gui_renderer_render_only(p->gui, 1, w, h);
    if (!rc) {
        for (size_t i = 0; i < p->ui.card_count; ++i)
            for (size_t j = 0; j < OVERVIEW_CARDS; ++j)
                if (p->ui.cards[i].member == p->previews[j].member)
                    picker_preview_draw(p->previews[j].view, as_sdl(p->ui.cards[i].frame),
                                        as_sdl(picker_pixels(&p->ui, p->ui.cards[i].box)));
    }
    return rc;
}

/* SDL may complete a native dialog on a different thread. */
static Uint32 chooser_event;
static void SDLCALL chosen(void *request, const char *const *files, int filter_index)
{
    (void)filter_index;
    SDL_Event e = {.user = {.type = chooser_event, .code = files ? 0 : -1, .data2 = request}};
    if (files && *files) e.user.data1 = SDL_strdup(*files);
    if (!SDL_PushEvent(&e)) SDL_free(e.user.data1);
}

bool picker_tab_choice(picker *p, const SDL_Event *e)
{
    if (!chooser_event || e->type != chooser_event) return false;
    char *path = e->user.data1;
    if (p && !p->ui.done && p->ui.browsing && p->request == (uintptr_t)e->user.data2) {
        p->ui.changed = true;
        p->ui.browsing = false;
        if (e->user.code) p->ui.message = "File chooser unavailable. Type the path instead.";
        if (path) {
            entry *field = &p->ui.inputs[p->ui.focus];
            size_t len = strlen(path);
            if (len >= sizeof field->text)
                p->ui.message = "Path too long";
            else if (!n2t_utf8_valid(path, len))
                p->ui.message = "Invalid UTF-8";
            else {
                strcpy(field->text, path);
                field->cursor = len;
                field->scroll = 0;
            }
        }
    }
    SDL_free(path);
    return true;
}

static void event(picker *p, SDL_Event e)
{
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) p->ui.done = true;
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        float scale = SDL_GetWindowPixelDensity(p->window);
        e.button.x *= scale;
        e.button.y *= scale;
    }
    if (e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_TEXT_INPUT ||
        e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_WHEEL)
        p->ui.changed = true;
    if (p->ui.browsing) return;
    if (e.type == SDL_EVENT_KEY_DOWN) {
        SDL_KeyboardEvent k = e.key;
        if ((k.mod & SDL_KMOD_CTRL) && k.key == SDLK_V) {
            char *s = SDL_GetClipboardText();
            if (s && (p->ui.searching || p->ui.renaming || p->ui.form) && !p->ui.confirm)
                picker_text(&p->ui, (n2t_string){s, strlen(s)});
            SDL_free(s);
        } else {
            unsigned key = SDL_GetScancodeFromKey(k.key, NULL);
            uint16_t mods = (k.mod & SDL_KMOD_CTRL ? N2T_MODIFIER_CTRL : 0) |
                            (k.mod & SDL_KMOD_SHIFT ? N2T_MODIFIER_SHIFT : 0) |
                            (k.mod & SDL_KMOD_ALT ? N2T_MODIFIER_ALT : 0) |
                            (k.mod & SDL_KMOD_GUI ? N2T_MODIFIER_SUPER : 0);
            picker_key(&p->ui,
                       (n2t_key_event){key, mods,
                                       k.repeat ? N2T_KEY_ACTION_REPEAT : N2T_KEY_ACTION_PRESS});
        }
    }
    if (e.type == SDL_EVENT_TEXT_INPUT)
        picker_text(&p->ui, (n2t_string){e.text.text, strlen(e.text.text)});
    if (e.type == SDL_EVENT_MOUSE_WHEEL) picker_scroll(&p->ui, e.wheel.y);
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT) {
        picker_click(&p->ui, e.button.x, e.button.y, e.button.clicks == 2);
        if (p->ui.browsing) {
            static uintptr_t next_request;
            if (!chooser_event) chooser_event = SDL_RegisterEvents(1);
            if (!chooser_event) {
                p->ui.browsing = false;
                p->ui.message = "File chooser unavailable. Type the path instead.";
                return;
            }
            p->request = ++next_request;
            if (p->ui.inputs[p->ui.focus].type && strcmp(p->ui.inputs[p->ui.focus].type, "file"))
                SDL_ShowOpenFolderDialog(chosen, (void *)p->request, p->window, NULL, false);
            else
                SDL_ShowOpenFileDialog(chosen, (void *)p->request, p->window, NULL, 0, NULL, false);
        }
    }
}
static int init_view(picker *p, const char *uri, const n2t_gui_config *cfg)
{
    p->gui = picker_renderer(p->renderer, cfg);
    if (!p->gui || !SDL_StartTextInput(p->window)) return -EIO;
    n2t_gui_renderer_cell_size(p->gui, &p->ui.grid.cw, &p->ui.grid.ch);
    p->uri = uri;
    p->cfg = cfg;
    return 0;
}

static void free_view(picker *p)
{
    /* Cancel all handshakes before waiting for any SSH child to exit. */
    for (size_t i = 0; i < OVERVIEW_CARDS; ++i) picker_preview_select(p->previews[i].view, 0);
    for (size_t i = 0; i < OVERVIEW_CARDS; ++i) picker_preview_destroy(p->previews[i].view);
    n2t_gui_renderer_destroy(p->gui);
    picker_free(&p->ui);
}

picker *picker_tab_create(SDL_Window *window, SDL_Renderer *renderer, const n2t_gui_config *cfg,
                          bool read_only, char *data, size_t size, const char *mode)
{
    picker *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->ui.local = true;
    p->ui.read_only = read_only;
    n2t_picker_mode kind = n2t_picker_parse_mode(mode);
    p->ui.overview = kind == PICKER_OVERVIEW;
    p->ui.tree = kind == PICKER_TREE;
    p->ui.running = kind == PICKER_RUNNING;
    p->ui.folders = kind == PICKER_FOLDERS;
    p->window = window;
    p->renderer = renderer;
    const char *uri = cfg->connect_uri;
    p->ui.origin = n2t_origin_parse(uri, read_only);
    if (!strncmp(uri, "ssh://", 6)) p->ui.host = uri + 6;
    FILE *input = fmemopen(data, size, "r");
    int rc = input ? picker_init(&p->ui, input) : -errno;
    if (input) fclose(input);
    if (rc || init_view(p, uri, cfg)) {
        picker_tab_destroy(p);
        return NULL;
    }
    return p;
}

void picker_tab_destroy(picker *p)
{
    if (!p) return;
    free_view(p);
    free(p);
}

int picker_tab_step(picker *p, bool *dirty)
{
    Uint64 now = SDL_GetTicks();
    if (!p->ui.overview || p->ui.confirm || p->ui.renaming || now < p->preview_tick) return 0;
    /* Collect initial replays promptly, then cap live updates at 30 Hz. */
    p->preview_tick = now + (now < p->startup_until ? 3 : 33);
    bool titles = false;
    for (size_t i = 0; i < OVERVIEW_CARDS; ++i) {
        preview_slot *slot = p->previews + i;
        if (!picker_preview_step(slot->view) || !slot->member) continue;
        *dirty = true;
        int rc = update_title(slot->member, picker_preview_title(slot->view));
        if (rc < 0) return rc;
        titles |= rc > 0;
    }
    if (!titles) return 0;
    int rc = picker_index(&p->ui);
    if (rc) return rc;
    picker_match(&p->ui);
    row *r = p->ui.current;
    if (!r || r->match >= p->ui.hits || p->ui.matches[r->match] != r)
        r = p->ui.hits ? p->ui.matches[0] : NULL;
    picker_select(&p->ui, r);
    return 0;
}

static void result_fields(picker *p, const char *fields[5])
{
    row *r = p->ui.form ? p->ui.form : p->ui.current;
    bool refresh = !strcmp(p->ui.action, "refresh");
    fields[0] = p->ui.action;
    fields[1] = refresh ? "" : r->value[KEY];
    fields[2] = !refresh && p->ui.form ? p->ui.inputs[NAME].text : "";
    fields[3] = "";
    fields[4] = !refresh && p->ui.form ? p->ui.inputs[p->ui.extra].text : "";
}

size_t picker_tab_event(picker *p, SDL_Event e, char *command, size_t size)
{
    if (p->ui.done) return 0;
    event(p, e);
    if (!p->ui.done) return 0;
    if (!p->ui.action)
        return SDL_strlcpy(command, p->ui.groups ? "tree close" : "picker close", size);
    if (p->ui.groups) {
        if (!strcmp(p->ui.action, "refresh")) return SDL_strlcpy(command, "tree", size);
        if (p->ui.renaming)
            return SDL_snprintf(command, size, "rename %s %s", p->ui.current->value[KEY],
                                p->ui.inputs[NAME].text);
        return SDL_snprintf(command, size, "%s %s", p->ui.action, p->ui.current->value[KEY]);
    }
    const char *fields[5];
    result_fields(p, fields);
    size_t len = SDL_strlcpy(command, "picker\t", size);
    size_t count = p->ui.form && strcmp(p->ui.action, "refresh") ? p->ui.extra - PATH : 0;
    for (size_t i = 0; i < 5 + count; ++i) {
        const char *value = i < 5 ? fields[i] : p->ui.inputs[PATH + i - 5].text;
        size_t n = strlen(value) + 1;
        if (len >= size || n > size - len) return SIZE_MAX;
        memcpy(command + len, value, n);
        len += n;
    }
    return len;
}
