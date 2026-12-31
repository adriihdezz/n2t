#ifndef N2T_SERVER_H
#define N2T_SERVER_H

#include "n2t_config.h"
#include "n2t_crypto.h"
#include "n2t_transport.h"
#include <sys/types.h>

typedef struct n2t_server n2t_server;
typedef enum n2t_client_transport_kind {
    N2T_CONN_RAW,
    N2T_CONN_WS,
    N2T_CONN_CRYPTO
} n2t_client_transport_kind;

/* Read and verify a raw secret or keypair. Wipe the key after use. */
int n2t_server_load_key(const char *path, n2t_keypair *key);

/* The server copies its configuration. Integer results are zero or negative
 * errno. A failed constructor returns NULL and sets errno. Crypto requires
 * a PSK and a key file containing a raw 32-byte secret or n2t_keypair. */
n2t_server *n2t_server_create(const n2t_server_config *cfg);
void n2t_server_destroy(n2t_server *srv);
int n2t_server_listen(n2t_server *srv);
int n2t_server_listen_unix(n2t_server *srv, const char *path);
int n2t_server_listen_tcp(n2t_server *srv, const char *host, uint16_t port);
int n2t_server_listen_ws(n2t_server *srv, const char *host, uint16_t port);

/* Takes ownership on success only. Inject peers before transport handshake.
 * All operations except stop belong to one event-loop thread. */
int n2t_server_add_client(n2t_server *srv, n2t_transport *t, n2t_client_transport_kind kind);
/* One destination account per server. Only a trusted host may inject a
 * private authenticated channel. Never derive grants from HELLO or a forwarder.
 * view_id identifies the delegated context across reconnects. Never reuse
 * IDs between contexts. Separate read-only and writer contexts. session_id
 * zero grants account-wide visibility. Revoke before changing a grant. */
typedef struct {
    uint64_t view_id, history_id, caps;
    uint32_t session_id;
    enum n2t_client_role role;
    bool writer, preview_only, timed, raw, refresh, pin_on_launch;
    bool rename, persist, stop, detach;
    /* Trusted PLUGIN delegation to an admitted output view. Set desktop_ui
     * for a private SESSION_CREATE producer, DESKTOP_LAYOUT for a manager,
     * or preview_only for an independent observer. Managers and observers
     * must match the output's session_id, including account-wide zero. */
    uint64_t desktop_view_id;
    bool desktop_ui;
    bool folder_picker; /* Reuse terminals by canonical launch directory. */
    bool spectator_history; /* Launch directly into a separate spectator slot. */
    bool control_only; /* A legacy presentation channel displays these leases. */
} n2t_grant;

int n2t_server_admit(n2t_server *, n2t_transport *, const n2t_grant *);
bool n2t_server_desktop_ready(const n2t_server *srv, uint64_t desktop_view_id);
/* Borrowed until the next server step. Excludes private UI and previews. */
const n2t_desktop_placement *n2t_server_desktop_target(const n2t_server *, uint64_t output_view_id);
bool n2t_server_desktop_window(n2t_server *, uint64_t output_view_id, const n2t_desktop_window *);
void n2t_server_desktop_overlay(n2t_server *, uint64_t ui_view_id, bool visible);
void n2t_server_desktop_clear_previews(n2t_server *s, uint64_t output_view_id);
/* Allow the successor layout manager to claim the picker's output lease once. */
void n2t_server_desktop_handoff(n2t_server *, uint64_t output_view_id, uint32_t session_id,
                                uint64_t manager_view_id);
/* Bind the first tabs claim to the control lease for this launch. */
bool n2t_server_desktop_bootstrap(n2t_server *, uint64_t output_view_id, uint64_t manager_view_id,
                                  uint32_t control_client, uint32_t session_id,
                                  const uint8_t launch_id[16]);
typedef struct {
    uint32_t bootstrap;
    bool saved, live;
} n2t_desktop_status;
n2t_desktop_status n2t_server_desktop_status(const n2t_server *, uint64_t manager_view_id);
/* Trusted host adapters for URI-only producers and legacy viewers. */
int n2t_server_bind_producer(n2t_server *, uint32_t session, pid_t child, n2t_transport *, bool allow_gpu);
int n2t_server_add_viewer(n2t_server *, n2t_transport *, uint64_t window);
int n2t_server_present(n2t_server *, uint32_t control_client, uint64_t window);
void n2t_server_revoke(n2t_server *, uint64_t view_id);

typedef struct {
    n2t_managed_info session;
    uint8_t activity;
} n2t_workspace_row;

/* Trusted destination supervisor. Return zero or a portable mgmt_code.
 * catalog supplies a borrowed, sorted snapshot after selection, probing
 * and descriptor validation. spawn must recheck generation, selected app,
 * file identity, environment, cwd and typed argv before starting the child.
 * Give only that child the private producer fd and assigned session ID.
 * Borrowed arguments expire on return. On success transfer exclusive wait
 * and signal ownership of the child to this server. Never wait for readiness
 * in these callbacks. Optionally transfer a nonblocking stderr reader via stderr_fd.
 * Install before admission and keep context alive. */
typedef struct {
    void *context;
    /* On input, generation is zero or a workspace snapshot the host may reuse. */
    int (*catalog)(void *, bool refresh, n2t_string priority, uint64_t *generation,
                   const n2t_catalog_item **items, uint32_t *count);
    int (*spawn)(void *, const n2t_session_launch *, uint32_t session_id, int producer_fd,
                 pid_t *child, int *stderr_fd);
    /* Private, service-exclusive destination runtime directory (0700).
     * Required to grant HISTORY. */
    const char *history_dir;
    /* Return true to consume validated desktop input before app delivery. */
    bool (*desktop_input)(void *, uint64_t view_id, uint16_t opcode, const uint8_t *payload,
                          size_t len, n2t_string program, bool readonly);
    /* Optional reuse policy for a selected index in the borrowed catalog snapshot. */
    bool (*reuse)(void *, uint32_t index);
    /* Only for admitted MOBILE_WORKSPACE outputs. Return borrowed storage.
     * The host resolves opaque folder IDs and chooses all launch settings. */
    n2t_string (*workspace_json)(void *, const n2t_workspace_row *, size_t count, size_t limit);
    int (*workspace_term)(void *, n2t_string folder, n2t_session_launch *);
} n2t_supervisor;
void n2t_server_set_supervisor(n2t_server *, const n2t_supervisor *);
/* Refresh connected mobile workspaces when the host's folder offers change. */
void n2t_server_workspace_changed(n2t_server *);

int n2t_server_step(n2t_server *srv, int timeout_ms);
int n2t_server_run(n2t_server *srv);
/* Async-signal-safe while the server is alive. */
void n2t_server_stop(n2t_server *srv);

#endif
