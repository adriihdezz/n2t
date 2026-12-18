#ifndef N2T_MSGPACK_H
#define N2T_MSGPACK_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    MP_NIL,
    MP_BOOL,
    MP_UINT,
    MP_INT,
    MP_FLOAT,
    MP_STR,
    MP_BIN,
    MP_ARRAY,
    MP_MAP,
    MP_EXT
} mp_type;
typedef struct {
    mp_type type;
    union {
        uint64_t u;
        int64_t i;
        double f;
        bool boolean;
    };
    int8_t ext;
    uint32_t count; /* bytes or container entries (pairs for maps) */
    const uint8_t *data;
    size_t len;
} n2t_mp;
/* Borrowed views. Retry incomplete input (0) with the same prefix.
 * Invalid data or nesting beyond 64 levels returns -EINVAL. */
ptrdiff_t n2t_mp_decode(const void *, size_t, n2t_mp *);
/* Advance a copy of a container's payload by one value, including map keys. */
bool mp_next(n2t_mp *, n2t_mp *);
bool mp_is(n2t_mp, const char *);

/* Zero initialize. Errors stick until free. Append disjoint data only. */
typedef struct {
    uint8_t *data;
    size_t len, cap;
    int error;
} mp_buf;
void mp_free(mp_buf *);
void mp_append(mp_buf *, const void *, size_t);
void mp_nil(mp_buf *);
void mp_bool(mp_buf *, bool);
void mp_uint(mp_buf *, uint64_t);
void mp_int(mp_buf *, int64_t);
void mp_float(mp_buf *, float);
void mp_double(mp_buf *, double);
void mp_str(mp_buf *, const char *);
void mp_string(mp_buf *, const void *, size_t);
void mp_bin(mp_buf *, const void *, size_t);
void mp_ext(mp_buf *, int8_t, const void *, size_t);
void mp_array(mp_buf *, uint32_t);
void mp_map(mp_buf *, uint32_t);
/* Append argc argument values after the envelope. */
void n2t_mp_pack_request(mp_buf *, uint32_t id, const char *method, uint32_t argc);
void n2t_mp_pack_notify(mp_buf *, const char *method, uint32_t argc);
#endif
