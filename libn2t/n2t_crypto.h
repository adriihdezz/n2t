#ifndef N2T_CRYPTO_H
#define N2T_CRYPTO_H
#include <stddef.h>
#include <stdint.h>

#define N2T_CRYPTO_MAX_CHUNK 65536u
#define N2T_CRYPTO_OVERHEAD 20u
#define N2T_CRYPTO_HELLO_SIZE 96u

typedef struct {
    uint8_t pub[32], sec[32];
} n2t_keypair;
typedef enum { N2T_CRYPTO_CLIENT, N2T_CRYPTO_SERVER } n2t_crypto_role;

/* Private session state. Never copy or reuse a live session. */
typedef struct {
    n2t_keypair local, ephemeral;
    uint8_t pin[32], psk[32], peer[32], hello[96], chain[32];
    uint8_t tx_key[32], rx_key[32];
    uint64_t tx_nonce, rx_nonce;
    unsigned state, pinned, has_psk;
} n2t_crypto;

/* All fallible calls return 0 on success, -1 on failure. Caller owns the
 * long-lived keypair. Use independent static keys for each endpoint.
 * Client requires a server pin. Server requires a client pin or PSK.
 * Use NULL for an absent pin or PSK. Both sides must agree on the PSK.
 * This is a custom protocol. Static public keys are visible on the wire.
 * A replayed hello can elicit a reply. Require a valid client record before
 * treating a client as live or performing any authenticated action. */
int n2t_crypto_keypair(n2t_keypair *key);
int n2t_crypto_handshake_init(n2t_crypto *s, n2t_crypto_role role, const n2t_keypair *local,
                              const uint8_t pin[32], const uint8_t psk[32]);
int n2t_crypto_client_hello(n2t_crypto *s, uint8_t out[96]);
int n2t_crypto_server_hello(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t out[96]);
int n2t_crypto_client_finish(n2t_crypto *s, const uint8_t *in, size_t len);
void n2t_crypto_destroy(n2t_crypto *s);

/* Disjoint buffers. Supply exactly one complete record to open. Drop the
 * connection on authentication failure. Nonces advance only on success. */
int n2t_crypto_seal(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t *out, size_t cap,
                    size_t *written);
int n2t_crypto_open(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t *out, size_t cap,
                    size_t *written);
#endif
