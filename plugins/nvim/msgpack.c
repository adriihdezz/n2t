#include "msgpack.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static uint64_t read_be(const uint8_t *p, unsigned n)
{
    uint64_t x = 0;
    while (n--)
        x = x << 8 | *p++;
    return x;
}

static ptrdiff_t decode(const uint8_t *p, size_t n, n2t_mp *v, unsigned depth)
{
    if (depth > 64)
        return -EINVAL;
    if (!n)
        return 0;
    unsigned t = *p, w = 0;
    size_t pos = 1;
    *v = (n2t_mp){0};
    if (t <= 0x7f) {
        v->type = MP_UINT;
        v->u = t;
        return 1;
    }
    if (t >= 0xe0) {
        v->type = MP_INT;
        v->i = (int)t - 256;
        return 1;
    }
    if (t < 0x90) {
        v->type = MP_MAP;
        v->count = t & 15;
    } else if (t < 0xa0) {
        v->type = MP_ARRAY;
        v->count = t & 15;
    } else if (t < 0xc0) {
        v->type = MP_STR;
        v->count = t & 31;
    } else if (t == 0xc0)
        return 1;
    else if (t == 0xc1)
        return -EINVAL;
    else if (t <= 0xc3) {
        v->type = MP_BOOL;
        v->boolean = t == 0xc3;
        return 1;
    } else if (t <= 0xc9) {
        v->type = t <= 0xc6 ? MP_BIN : MP_EXT;
        w = 1u << ((t - 0xc4) % 3);
    } else if (t <= 0xd3) {
        w = t < 0xcc ? (t == 0xca ? 4 : 8) : 1u << (t & 3);
        if (n <= w)
            return 0;
        uint64_t x = read_be(p + 1, w);
        if (t == 0xca) {
            uint32_t bits = (uint32_t)x;
            float f;
            memcpy(&f, &bits, 4);
            v->type = MP_FLOAT;
            v->f = f;
        } else if (t == 0xcb) {
            v->type = MP_FLOAT;
            memcpy(&v->f, &x, 8);
        } else if (t < 0xd0) {
            v->type = MP_UINT;
            v->u = x;
        } else {
            v->type = MP_INT;
            uint64_t sign = UINT64_C(1) << (8 * w - 1);
            v->i = x & sign ? -1 - (int64_t)((sign - 1) - (x - sign)) : (int64_t)x;
        }
        return 1 + w;
    } else if (t <= 0xd8) {
        v->type = MP_EXT;
        v->count = 1u << (t - 0xd4);
    } else if (t <= 0xdb) {
        v->type = MP_STR;
        w = 1u << (t - 0xd9);
    } else {
        v->type = t <= 0xdd ? MP_ARRAY : MP_MAP;
        w = t & 1 ? 4 : 2;
    }
    if (w) {
        if (n <= w)
            return 0;
        v->count = (uint32_t)read_be(p + 1, w);
        pos += w;
    }
    if (v->type == MP_EXT) {
        if (pos == n)
            return 0;
        v->ext = (int8_t)p[pos++];
    }
    v->data = p + pos;
    if (v->type == MP_ARRAY || v->type == MP_MAP) {
        uint64_t left = (uint64_t)v->count * (v->type == MP_MAP ? 2 : 1);
        while (left--) {
            n2t_mp child;
            ptrdiff_t used = decode(p + pos, n - pos, &child, depth + 1);
            if (used <= 0)
                return used;
            pos += (size_t)used;
        }
    } else {
        if (v->count > n - pos)
            return 0;
        pos += v->count;
    }
    v->len = pos - (size_t)(v->data - p);
    return (ptrdiff_t)pos;
}
ptrdiff_t n2t_mp_decode(const void *p, size_t n, n2t_mp *v)
{
    if (!v || (!p && n) || n > PTRDIFF_MAX)
        return -EINVAL;
    return decode(p, n, v, 0);
}
bool mp_next(n2t_mp *a, n2t_mp *v)
{
    ptrdiff_t used = n2t_mp_decode(a->data, a->len, v);
    if (used <= 0)
        return false;
    a->data += used;
    a->len -= (size_t)used;
    return true;
}
bool mp_is(n2t_mp v, const char *s)
{
    return v.type == MP_STR && v.len == strlen(s) && !memcmp(v.data, s, v.len);
}

void mp_free(mp_buf *b)
{
    free(b->data);
    *b = (mp_buf){0};
}

void mp_append(mp_buf *b, const void *p, size_t n)
{
    if (b->error || !n)
        return;
    if (!p || n > PTRDIFF_MAX - b->len) {
        b->error = -EINVAL;
        return;
    }
    size_t need = b->len + n;
    if (need > b->cap) {
        size_t cap = need > PTRDIFF_MAX / 2 ? need : need * 2 + 32;
        uint8_t *tmp = realloc(b->data, cap);
        if (!tmp) {
            b->error = -ENOMEM;
            return;
        }
        b->data = tmp;
        b->cap = cap;
    }
    memcpy(b->data + b->len, p, n);
    b->len = need;
}

static void put(mp_buf *b, unsigned tag, uint64_t x, unsigned w)
{
    uint8_t bytes[9] = {(uint8_t)tag};
    for (unsigned i = w; i; i--) {
        bytes[i] = (uint8_t)x;
        x >>= 8;
    }
    mp_append(b, bytes, 1 + w);
}

void mp_nil(mp_buf *b) { put(b, 0xc0, 0, 0); }
void mp_bool(mp_buf *b, bool x) { put(b, 0xc2 + x, 0, 0); }
static void integer(mp_buf *b, unsigned tag, uint64_t x, uint64_t magnitude)
{
    unsigned k = magnitude <= UINT8_MAX    ? 0
                 : magnitude <= UINT16_MAX ? 1
                 : magnitude <= UINT32_MAX ? 2
                                           : 3;
    put(b, tag + k, x, 1u << k);
}

void mp_uint(mp_buf *b, uint64_t x)
{
    if (x < 128)
        put(b, (unsigned)x, 0, 0);
    else
        integer(b, 0xcc, x, x);
}

void mp_int(mp_buf *b, int64_t x)
{
    if (x >= 0)
        mp_uint(b, (uint64_t)x);
    else if (x >= -32)
        put(b, (uint8_t)x, 0, 0);
    else
        integer(b, 0xd0, (uint64_t)x, (uint64_t)(-1 - x) * 2);
}

void mp_float(mp_buf *b, float x)
{
    uint32_t u;
    memcpy(&u, &x, 4);
    put(b, 0xca, u, 4);
}

void mp_double(mp_buf *b, double x)
{
    uint64_t u;
    memcpy(&u, &x, 8);
    put(b, 0xcb, u, 8);
}

static void blob(mp_buf *b, unsigned tag, const void *p, size_t n, int8_t type)
{
    if (n > UINT32_MAX || (!p && n)) {
        b->error = -EINVAL;
        return;
    }
    if (tag == 0xd9 && n < 32)
        put(b, 0xa0 + (unsigned)n, 0, 0);
    else if (tag == 0xc7 && n && n <= 16 && !(n & (n - 1))) {
        unsigned k = 0;
        while ((1u << k) < n)
            k++;
        put(b, 0xd4 + k, 0, 0);
    } else
        integer(b, tag, n, n);
    if (tag == 0xc7)
        put(b, (uint8_t)type, 0, 0);
    mp_append(b, p, n);
}

void mp_string(mp_buf *b, const void *p, size_t n) { blob(b, 0xd9, p, n, 0); }
void mp_str(mp_buf *b, const char *s) { mp_string(b, s, strlen(s)); }
void mp_bin(mp_buf *b, const void *p, size_t n) { blob(b, 0xc4, p, n, 0); }
void mp_ext(mp_buf *b, int8_t t, const void *p, size_t n) { blob(b, 0xc7, p, n, t); }
static void container(mp_buf *b, unsigned fix, unsigned tag, uint32_t n)
{
    if (n < 16)
        put(b, fix + n, 0, 0);
    else
        put(b, tag + (n > 65535), n, n > 65535 ? 4 : 2);
}

void mp_array(mp_buf *b, uint32_t n) { container(b, 0x90, 0xdc, n); }
void mp_map(mp_buf *b, uint32_t n) { container(b, 0x80, 0xde, n); }
void n2t_mp_pack_request(mp_buf *b, uint32_t id, const char *s, uint32_t n)
{
    mp_array(b, 4);
    mp_uint(b, 0);
    mp_uint(b, id);
    mp_str(b, s);
    mp_array(b, n);
}

void n2t_mp_pack_notify(mp_buf *b, const char *s, uint32_t n)
{
    mp_array(b, 3);
    mp_uint(b, 2);
    mp_str(b, s);
    mp_array(b, n);
}
