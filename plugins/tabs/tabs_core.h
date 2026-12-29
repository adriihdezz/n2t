#ifndef N2T_TABS_CORE_H
#define N2T_TABS_CORE_H

#include "n2t_ui.h"
#include "n2t_activity.h"
#include "../../gui/n2t_origin.h"
#include <stdbool.h>
#include <sys/stat.h>
#include <unistd.h>

enum { TABS_MAX = 512, TABS_HEIGHT = 32, TABS_LOOSE = 65535, TABS_NAME_CAP = 1801 };

uint32_t tabs_strip_height(void);

typedef struct {
    uint32_t session;
    uint8_t launch[16];
} tabs_id;

typedef struct {
    tabs_id id;
    uint16_t group; /* Zero is this window, then saved groups, then loose sessions. */
    uint16_t mode;
    uint8_t lease[24];
} tabs_member;

typedef struct {
    tabs_member member;
    n2t_activity activity, reported;
    bool pinned, managed, timed, ack_pending;
    char name[TABS_NAME_CAP];
} tabs_row;

typedef struct {
    tabs_row rows[TABS_MAX];
    size_t count;
    tabs_id active, selected, prompt;
    tabs_member popout;
    n2t_ui popup;
    uint64_t prompt_frame;
    n2t_origin origin;
    bool readonly, presented, confirm, renaming, pressing, dragging, attention_only;
    tabs_id drag_id;
    float drag_start_x;
    char draft[TABS_NAME_CAP];
} tabs_state;

typedef struct {
    uint64_t desktop;
    tabs_id active;
    uint32_t count;
    tabs_member members[TABS_MAX];
} tabs_checkpoint;

static inline bool tabs_save(int fd, uint64_t desktop, const tabs_state *tabs)
{
    tabs_checkpoint data = {.desktop = desktop, .active = tabs->active, .count = tabs->count};
    for (size_t i = 0; i < tabs->count; i++)
        data.members[i] = tabs->rows[i].member;
    return pwrite(fd, &data, sizeof data, 0) == sizeof data;
}

static inline bool tabs_load_checkpoint(int fd, uint64_t desktop, tabs_state *tabs, bool *reattach)
{
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_nlink && (st.st_mode & 077)))
        return false;
    tabs_checkpoint data;
    ssize_t n = pread(fd, &data, sizeof data, 0);
    if (!n)
        return true;
    if (n != sizeof data || data.count > TABS_MAX)
        return false;
    if (reattach)
        *reattach = data.desktop && data.desktop != desktop;
    tabs->count = 0;
    tabs->active = tabs->selected = data.active;
    for (size_t i = 0; i < data.count; i++) {
        tabs_member m = data.members[i];
        if (!m.id.session || (i && data.members[i - 1].group > m.group) ||
            (m.group ? m.mode != 0
                     : m.mode != N2T_VIEW_MODE_WRITER && m.mode != N2T_VIEW_MODE_SPECTATOR))
            return false;
        if (!m.group && data.desktop != desktop) {
            if (!reattach || !*reattach || (tabs->readonly && m.mode != N2T_VIEW_MODE_SPECTATOR))
                continue;
            m = (tabs_member){.id = m.id, .mode = m.mode};
        }
        tabs->rows[tabs->count++] = (tabs_row){.member = m};
    }
    return true;
}

static inline bool tabs_load(int fd, uint64_t desktop, tabs_state *tabs)
{
    return tabs_load_checkpoint(fd, desktop, tabs, NULL);
}

bool tabs_same(tabs_id a, tabs_id b);
bool tabs_begin_popout(tabs_state *s);
bool tabs_finish_popout(tabs_state *s, bool launched, bool (*layout)(void),
                        bool (*release)(tabs_row *, uint16_t, tabs_id));
size_t tabs_find(const tabs_state *s, tabs_id id);
size_t tabs_window(const tabs_state *s);
bool tabs_snapshot(tabs_state *s, n2t_bytes rows);
bool tabs_update(tabs_row *row, n2t_managed_info info);
bool tabs_activity(tabs_state *s, uint32_t session, n2t_event_publish event);
bool tabs_focus(tabs_state *s, size_t index);
size_t tabs_overview_selection(tabs_state *s);
bool tabs_writable(const tabs_state *s, size_t index);
bool tabs_switch(tabs_state *s, const char *command);
uint16_t tabs_free_group(const tabs_state *s);
bool tabs_direction(const tabs_state *s, size_t index, const char *direction, bool moving,
                    uint16_t *group, size_t *column);
void tabs_transfer(tabs_state *s, size_t index, uint16_t group, size_t column);
void tabs_cancel(tabs_state *s);
bool tabs_modal(tabs_state *s, size_t index, const char *command);
enum { TABS_CANCEL = N2T_CONFIRM_NO, TABS_CONFIRM = N2T_CONFIRM_YES, TABS_NAME };
int tabs_draw(tabs_state *s, uint32_t width, uint32_t height, n2t_draw_builder *draw);
typedef enum { TABS_PTR_NONE, TABS_PTR_REDRAW, TABS_PTR_COMMIT } tabs_ptr_result;
tabs_ptr_result tabs_pointer(tabs_state *s, uint32_t width, const n2t_pointer_event *ev);
int tabs_layout(const tabs_state *s, const n2t_desktop_event *event, uint32_t strip,
                uint8_t stack[154], n2t_desktop_set_layout *layout);
#endif
