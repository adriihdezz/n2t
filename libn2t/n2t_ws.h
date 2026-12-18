#ifndef N2T_WS_H
#define N2T_WS_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define N2T_WS_MAX_HTTP 8192u
/* Includes the 12-byte n2t wire header. */
#define N2T_WS_MAX_PAYLOAD (16u * 1024u * 1024u + 12u)
#define N2T_WS_MAX_HEADER 14u
enum {
    N2T_WS_OK = 0,
    N2T_WS_MORE = 1,
    N2T_WS_INVALID = -1,
    N2T_WS_UNSUPPORTED = -2,
    N2T_WS_TOO_LARGE = -3
};
enum {
    N2T_WS_CONTINUATION = 0,
    N2T_WS_BINARY = 2,
    N2T_WS_CLOSE = 8,
    N2T_WS_PING = 9,
    N2T_WS_PONG = 10
};

typedef struct {
    bool fin;
    uint8_t opcode;
    uint8_t *payload;
    size_t len;
} n2t_ws_frame;

/* Parsers consume one header/frame, leaving trailing input to the caller.
 * MORE means retry with additional bytes. Length outputs valid on OK only.
 * HTTP builders include a terminating NUL in capacity but exclude it from
 * written. Supply a fresh random 16-byte nonce for each client request.
 * key holds the resulting 24-character Base64 string plus NUL. */
int n2t_ws_build_client_request(const char *host, const char *path, const uint8_t nonce[16],
                                char key[25], char *out, size_t cap, size_t *written);
int n2t_ws_parse_upgrade(const char *in, size_t len, char key[25], size_t *consumed);
int n2t_ws_build_accept(const char *key, char *out, size_t cap, size_t *written);
int n2t_ws_verify_server_accept(const char *in, size_t len, const char *key, size_t *consumed);

/* from_client describes the sender. Provide a fresh unpredictable four-byte
 * mask for every client frame and NULL for server frames. Encode into a
 * disjoint buffer. Decode unmasks in place and borrows the payload on OK.
 * Caller tracks binary/continuation ordering and total reassembly size
 * across frames, allowing interleaved controls. */
int n2t_ws_encode_frame(bool from_client, const uint8_t mask[4], const n2t_ws_frame *frame,
                        uint8_t *out, size_t cap, size_t *written);
int n2t_ws_decode_frame(bool from_client, uint8_t *in, size_t len, n2t_ws_frame *frame,
                        size_t *consumed);
/* Reject an oversized data frame as soon as its length is available.
 * The remaining message budget excludes interleaved control frames. */
int n2t_ws_decode_frame_limited(bool from_client, uint8_t *in, size_t len, size_t remaining,
                                n2t_ws_frame *frame, size_t *consumed);
#endif
