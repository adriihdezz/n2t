#ifndef N2T_COMMANDS_H
#define N2T_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

enum {
    N2T_CHORD_CTRL = 1,
    N2T_CHORD_ALT = 2,
    N2T_CHORD_SHIFT = 4,
    N2T_CHORD_SUPER = 8,
    N2T_CHORD_LEADER = 16,
    N2T_CHORD_SIZE = 40,
    N2T_COMMAND_KEYS = 16
};
/* Logical US key position (USB page 7), with normalized modifier bits above.
 * Leader+ is display notation. Lua mappings take a suffix alone. */
typedef struct {
    unsigned key, mods;
} n2t_chord;
bool n2t_chord_parse(const char *text, n2t_chord *out);
bool n2t_chord_format(n2t_chord chord, char out[N2T_CHORD_SIZE]);

typedef struct n2t_commands n2t_commands;
typedef struct {
    const char *id, *description, *context;
    const char *shortcuts[N2T_COMMAND_KEYS];
    bool available, read_only_allowed, requires_app;
} n2t_command_spec;

typedef struct {
    const char *component; /* NULL, overview, picker, search or modal */
    const char *app;       /* focused app ID only */
    bool editing, form, configurable, session_list, manageable, accept_allowed, prompt;
    bool read_only, target_read_only, private_ui;
    uint64_t epoch, session_id, launch_id;
    /* Optional layout translation for physical defaults, indexed by USB usage. */
    const n2t_chord *layout; /* 256 entries, zero means identity */
} n2t_command_focus;

typedef struct {
    const char *id, *description, *context;
    size_t count;
    char keys[N2T_COMMAND_KEYS][2 * N2T_CHORD_SIZE + 6];
} n2t_command_help;

/* One registry per desktop and input source. Registration is for trusted,
 * already authorized records. Strings are copied. Diagnostics may be NULL. */
n2t_commands *n2t_commands_new(const char *host, FILE *diagnostics);
void n2t_commands_free(n2t_commands *commands);
bool n2t_commands_register(n2t_commands *commands, const n2t_command_spec *spec);
bool n2t_commands_available(n2t_commands *commands, const char *id, bool available);
/* Trusted Lua source returning Config. NULL prefix overrides mean absent. */
bool n2t_commands_load(n2t_commands *commands, const char *source, const char *cli_prefix,
                       const char *saved_prefix);
/* Resolve Lua modules beside the source file before searching the usual paths. */
bool n2t_commands_load_with_path(n2t_commands *commands, const char *source, const char *path,
                                 const char *cli_prefix, const char *saved_prefix);
/* Re-resolve after changes and before dispatch. Advance epoch on focus,
 * authority or target change. Returns number of conflicting event chords. */
size_t n2t_commands_resolve(n2t_commands *commands, const n2t_command_focus *focus);
size_t n2t_commands_help(const n2t_commands *commands, n2t_command_help *rows, size_t capacity);

typedef enum {
    N2T_CMD_DOWN,
    N2T_CMD_REPEAT,
    N2T_CMD_UP,
    N2T_CMD_TEXT,
    N2T_CMD_PREEDIT,
    N2T_CMD_POINTER,
    N2T_CMD_BLUR,
    N2T_CMD_CLOSE,
    N2T_CMD_PRESENTED,
    N2T_CMD_RESIZE,
    N2T_CMD_RENAME,
    N2T_CMD_POINTER_UP,
    N2T_CMD_ACTION
} n2t_command_event_type;
typedef enum { N2T_STOP_NONE, N2T_STOP_CANCEL, N2T_STOP_CONFIRM } n2t_stop_choice;
n2t_stop_choice n2t_commands_stop_choice(const n2t_commands *commands);
typedef struct {
    n2t_command_event_type type;
    uint64_t epoch, ms, serial; /* unique nonzero press serial, zero for independent text */
    n2t_chord chord;
    unsigned usage; /* actual USB usage, zero if absent */
    n2t_stop_choice hit; /* Current button for left POINTER / POINTER_UP only. */
    const char *id; /* Stable desktop command ID for ACTION only. */
} n2t_command_event;
typedef enum {
    N2T_CMD_CONSUME,
    N2T_CMD_PASS,
    N2T_CMD_INVOKE,
    N2T_CMD_PROMPT,
    N2T_CMD_CONFIRMED
} n2t_command_route;
/* PASS goes only to the current authorized target (private editor for RO).
 * PROMPT requests display. Only CONFIRMED requests a stop, subject to the
 * server rechecking both captured IDs and the grant at commit. */
typedef struct {
    n2t_command_route route;
    const char *id;
    uint64_t session_id, launch_id;
} n2t_command_result;
n2t_command_result n2t_commands_event(n2t_commands *commands, n2t_command_event event);
#endif
