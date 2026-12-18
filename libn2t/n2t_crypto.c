#include "n2t_crypto.h"
#include <sodium.h>
#include <string.h>

enum { CLIENT_START = 1, SERVER_START, WAIT_REPLY, READY };

void n2t_crypto_destroy(n2t_crypto *s) {
    if (s)
        sodium_memzero(s, sizeof *s);
}

static int fail(n2t_crypto *s) {
    n2t_crypto_destroy(s);
    return -1;
}

int n2t_crypto_keypair(n2t_keypair *key) {
    if (!key || sodium_init() < 0)
        return -1;
    return crypto_box_keypair(key->pub, key->sec);
}

int n2t_crypto_handshake_init(n2t_crypto *s, n2t_crypto_role role, const n2t_keypair *local,
                              const uint8_t pin[32], const uint8_t psk[32]) {
    if (!s)
        return -1;
    n2t_crypto_destroy(s);
    if (!local || (role != N2T_CRYPTO_CLIENT && role != N2T_CRYPTO_SERVER) ||
        (!pin && (role == N2T_CRYPTO_CLIENT || !psk)) || sodium_init() < 0)
        return -1;
    if (crypto_scalarmult_base(s->local.pub, local->sec) ||
        sodium_memcmp(s->local.pub, local->pub, 32))
        return fail(s);
    memcpy(s->local.sec, local->sec, 32);
    if (pin) {
        memcpy(s->pin, pin, 32);
        s->pinned = 1;
    }
    if (psk) {
        memcpy(s->psk, psk, 32);
        s->has_psk = 1;
    }
    if (n2t_crypto_keypair(&s->ephemeral))
        return fail(s);
    s->state = role == N2T_CRYPTO_CLIENT ? CLIENT_START : SERVER_START;
    return 0;
}

/* Each hello is static public || ephemeral public || 32-byte MAC.
 * First chain binds responder identity, PSK presence, ss and es. Second
 * chain adds ee and se. All DH names are in initiator/responder order.
 * MAC and traffic keys use separate labels and fixed-width transcripts. */
static void hash(uint8_t out[32], const uint8_t key[32], uint8_t label, const uint8_t *a,
                 size_t na, const uint8_t *b, size_t nb) {
    static const uint8_t domain[] = "n2t-X25519-BLAKE2b-ChaChaPoly-v1";
    crypto_generichash_blake2b_state h;
    crypto_generichash_blake2b_init(&h, key, 32, 32);
    crypto_generichash_blake2b_update(&h, domain, sizeof domain - 1);
    crypto_generichash_blake2b_update(&h, &label, 1);
    crypto_generichash_blake2b_update(&h, a, na);
    crypto_generichash_blake2b_update(&h, b, nb);
    crypto_generichash_blake2b_final(&h, out, 32);
    sodium_memzero(&h, sizeof h);
}

static int mix(n2t_crypto *s, int second, const uint8_t *sec1, const uint8_t *pub1,
               const uint8_t *sec2, const uint8_t *pub2, const uint8_t *server) {
    uint8_t dh[64], next[32];
    int bad = crypto_scalarmult(dh, sec1, pub1) || crypto_scalarmult(dh + 32, sec2, pub2);
    if (!bad) {
        hash(next, second ? s->chain : s->psk, second ? 3 : 1 + s->has_psk, server, 32, dh, 64);
        memcpy(s->chain, next, 32);
    }
    sodium_memzero(next, sizeof next);
    sodium_memzero(dh, sizeof dh);
    return bad;
}

static void public_keys(const n2t_crypto *s, uint8_t *out) {
    memcpy(out, s->local.pub, 32);
    memcpy(out + 32, s->ephemeral.pub, 32);
}

int n2t_crypto_client_hello(n2t_crypto *s, uint8_t out[96]) {
    if (!s || s->state != CLIENT_START || !out)
        return fail(s);
    public_keys(s, s->hello);
    if (mix(s, 0, s->local.sec, s->pin, s->ephemeral.sec, s->pin, s->pin))
        return fail(s);
    hash(s->hello + 64, s->chain, 4, s->pin, 32, s->hello, 64);
    memcpy(out, s->hello, 96);
    s->state = WAIT_REPLY;
    return 0;
}

static void finish(n2t_crypto *s, const uint8_t *reply, int client) {
    hash(s->tx_key, s->chain, client ? 6 : 7, s->hello, 96, reply, 96);
    hash(s->rx_key, s->chain, client ? 7 : 6, s->hello, 96, reply, 96);
    memcpy(s->peer, client ? reply : s->hello, 32);
    sodium_memzero(&s->ephemeral, sizeof s->ephemeral);
    sodium_memzero(&s->local, sizeof s->local);
    sodium_memzero(s->chain, 32);
    sodium_memzero(s->psk, 32);
    s->state = READY;
}

int n2t_crypto_server_hello(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t out[96]) {
    uint8_t mac[32];
    if (!s || s->state != SERVER_START || !in || len != 96 || !out ||
        (s->pinned && sodium_memcmp(s->pin, in, 32)))
        return fail(s);
    if (mix(s, 0, s->local.sec, in, s->local.sec, in + 32, s->local.pub))
        return fail(s);
    hash(mac, s->chain, 4, s->local.pub, 32, in, 64);
    if (sodium_memcmp(mac, in + 64, 32))
        return fail(s);
    memcpy(s->hello, in, 96);
    if (mix(s, 1, s->ephemeral.sec, in + 32, s->ephemeral.sec, in, s->local.pub))
        return fail(s);
    public_keys(s, out);
    hash(out + 64, s->chain, 5, s->hello, 96, out, 64);
    finish(s, out, 0);
    return 0;
}

int n2t_crypto_client_finish(n2t_crypto *s, const uint8_t *in, size_t len) {
    uint8_t mac[32];
    if (!s || s->state != WAIT_REPLY || !in || len != 96 || sodium_memcmp(s->pin, in, 32))
        return fail(s);
    if (mix(s, 1, s->ephemeral.sec, in + 32, s->local.sec, in + 32, in))
        return fail(s);
    hash(mac, s->chain, 5, s->hello, 96, in, 64);
    if (sodium_memcmp(mac, in + 64, 32))
        return fail(s);
    finish(s, in, 1);
    return 0;
}

static void little(uint8_t *dst, uint64_t value, unsigned n) {
    for (unsigned i = 0; i < n; i++)
        dst[i] = (uint8_t)(value >> (8 * i));
}

int n2t_crypto_seal(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t *out, size_t cap,
                    size_t *written) {
    uint8_t nonce[12] = {0};
    if (!s || s->state != READY || s->tx_nonce == UINT64_MAX || (!in && len) || !out ||
        !written || len > N2T_CRYPTO_MAX_CHUNK || cap < len + 20)
        return -1;
    little(nonce + 4, s->tx_nonce, 8);
    little(out, len + 16, 4);
    if (crypto_aead_chacha20poly1305_ietf_encrypt(out + 4, NULL, in, len, out, 4, NULL, nonce,
                                                  s->tx_key))
        return -1;
    s->tx_nonce++;
    *written = len + 20;
    return 0;
}

int n2t_crypto_open(n2t_crypto *s, const uint8_t *in, size_t len, uint8_t *out, size_t cap,
                    size_t *written) {
    uint8_t nonce[12] = {0}, prefix[4];
    if (!s || s->state != READY || s->rx_nonce == UINT64_MAX || !in || !out || !written ||
        len < 20 || len > N2T_CRYPTO_MAX_CHUNK + 20 || cap < len - 20)
        return -1;
    little(prefix, len - 4, 4);
    if (memcmp(prefix, in, 4))
        return -1;
    little(nonce + 4, s->rx_nonce, 8);
    if (crypto_aead_chacha20poly1305_ietf_decrypt(out, NULL, NULL, in + 4, len - 4, in, 4,
                                                  nonce, s->rx_key))
        return -1;
    s->rx_nonce++;
    *written = len - 20;
    return 0;
}
