#ifndef N2T_WASM_WS_H
#define N2T_WASM_WS_H

#include "n2t_client.h"
#include "n2t_frame.h"

int n2t_wasm_ws_message(n2t_frame_reader *rx, const uint8_t *data, size_t len);

/* Browser builds link this adapter in place of the blocking socket client.
 * Open queues HELLO. Call ready each tick until it returns 1 (0 pending,
 * negative errno on failure). Destroy with n2t_client_destroy. */
int n2t_wasm_ws_open(n2t_client **out, const char *url, enum n2t_client_role role, uint64_t caps);
int n2t_wasm_ws_ready(n2t_client *client);

#endif
