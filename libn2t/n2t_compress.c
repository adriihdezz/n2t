#include "n2t_compress.h"

#include <errno.h>
#include <limits.h>
#include <lz4.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>
#include <zstd_errors.h>

static int check_buffers(void *dst, size_t cap, const void *src, size_t len)
{
    if (len > N2T_MAX_PAYLOAD_LEN || cap > N2T_MAX_PAYLOAD_LEN)
        return -EMSGSIZE;
    if ((!dst && cap) || (!src && len)) return -EINVAL;
    return 0;
}

int n2t_compress_lz4(void *dst, size_t cap, const void *src, size_t len)
{
    if (len > (size_t)INT_MAX || cap > (size_t)INT_MAX) return -EMSGSIZE;
    if (cap > N2T_MAX_PAYLOAD_LEN) cap = N2T_MAX_PAYLOAD_LEN;
    int rc = check_buffers(dst, cap, src, len);
    if (rc < 0) return rc;
    if (!cap) return -ENOBUFS;
    int n = LZ4_compress_default(len ? src : "", dst, (int)len, (int)cap);
    return n ? n : -ENOBUFS;
}

int n2t_decompress_lz4(void *dst, size_t max_out, const void *src, size_t len)
{
    if (len > (size_t)INT_MAX || max_out > (size_t)INT_MAX) return -EMSGSIZE;
    int rc = check_buffers(dst, max_out, src, len);
    if (rc < 0) return rc;
    if (!len) return -EINVAL;
    char dummy;
    int n = LZ4_decompress_safe(src, max_out ? dst : &dummy, (int)len, (int)max_out);
    return n < 0 ? -EINVAL : n;
}

static int zstd_result(size_t n)
{
    if (!ZSTD_isError(n)) return (int)n;
    switch (ZSTD_getErrorCode(n)) {
    case ZSTD_error_dstSize_tooSmall: return -ENOBUFS;
    case ZSTD_error_memory_allocation: return -ENOMEM;
    default: return -EINVAL;
    }
}

typedef struct {
    ZSTD_CCtx *compress;
    ZSTD_DCtx *decompress;
} zstd_contexts;

static pthread_key_t contexts_key;
static int key_error;

static void free_contexts(void *ptr)
{
    zstd_contexts *ctx = ptr;
    ZSTD_freeCCtx(ctx->compress);
    ZSTD_freeDCtx(ctx->decompress);
    free(ctx);
}

static void init_contexts_key(void)
{
    key_error = pthread_key_create(&contexts_key, free_contexts);
}

static zstd_contexts *thread_contexts(void)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, init_contexts_key);
    if (key_error) return NULL;
    zstd_contexts *ctx = pthread_getspecific(contexts_key);
    if (!ctx) {
        ctx = calloc(1, sizeof *ctx);
        if (ctx && pthread_setspecific(contexts_key, ctx)) {
            free(ctx);
            return NULL;
        }
    }
    return ctx;
}

int n2t_compress_zstd(void *dst, size_t cap, const void *src, size_t len)
{
    return n2t_compress_zstd_prefix(dst, cap, src, len, (n2t_bytes){0});
}

int n2t_compress_zstd_prefix(void *dst, size_t cap, const void *src, size_t len,
                             n2t_bytes prefix)
{
    if (prefix.len > N2T_MAX_PAYLOAD_LEN || (prefix.len && !prefix.data)) return -EINVAL;
    if (cap > N2T_MAX_PAYLOAD_LEN) cap = N2T_MAX_PAYLOAD_LEN;
    int rc = check_buffers(dst, cap, src, len);
    if (rc < 0) return rc;
    if (!cap) return -ENOBUFS;
    zstd_contexts *ctx = thread_contexts();
    if (!ctx) return -ENOMEM;
    if (!ctx->compress) ctx->compress = ZSTD_createCCtx();
    if (!ctx->compress) return -ENOMEM;
    if (prefix.len) {
        rc = zstd_result(ZSTD_CCtx_setParameter(ctx->compress, ZSTD_c_compressionLevel, 1));
        if (rc < 0) return rc;
        rc = zstd_result(ZSTD_CCtx_refPrefix(ctx->compress, prefix.data, prefix.len));
        if (rc < 0) return rc;
        return zstd_result(ZSTD_compress2(ctx->compress, dst, cap, len ? src : "", len));
    }
    return zstd_result(ZSTD_compressCCtx(ctx->compress, dst, cap, len ? src : "", len, 1));
}

int n2t_decompress_zstd(void *dst, size_t max_out, const void *src, size_t len)
{
    return n2t_decompress_zstd_prefix(dst, max_out, src, len, (n2t_bytes){0});
}

int n2t_decompress_zstd_prefix(void *dst, size_t max_out, const void *src, size_t len,
                               n2t_bytes prefix)
{
    if (prefix.len > N2T_MAX_PAYLOAD_LEN || (prefix.len && !prefix.data)) return -EINVAL;
    int rc = check_buffers(dst, max_out, src, len);
    if (rc < 0) return rc;
    if (!len) return -EINVAL;
    unsigned long long size = ZSTD_getFrameContentSize(src, len);
    if (size == ZSTD_CONTENTSIZE_ERROR) return -EINVAL;
    if (size != ZSTD_CONTENTSIZE_UNKNOWN && size > max_out) return -EMSGSIZE;
    /* Require one ordinary frame, excluding skippable and concatenated frames. */
    if (len < 4 || memcmp(src, "\x28\xb5\x2f\xfd", 4) != 0 ||
        ZSTD_findFrameCompressedSize(src, len) != len)
        return -EINVAL;
    char dummy;
    zstd_contexts *ctx = thread_contexts();
    if (!ctx) return -ENOMEM;
    if (!ctx->decompress) ctx->decompress = ZSTD_createDCtx();
    if (!ctx->decompress) return -ENOMEM;
    if (prefix.len) {
        rc = zstd_result(ZSTD_DCtx_refPrefix(ctx->decompress, prefix.data, prefix.len));
        if (rc < 0) return rc;
    }
    return zstd_result(ZSTD_decompressDCtx(ctx->decompress, max_out ? dst : &dummy,
                                           max_out, src, len));
}

static int copy_pixels(void *dst, size_t cap, const void *src, size_t len)
{
    int rc = check_buffers(dst, cap, src, len);
    if (rc < 0) return rc;
    if (len > cap) return -ENOBUFS;
    if (len) memcpy(dst, src, len);
    return (int)len;
}

int n2t_raster_compress(uint16_t flags, void *dst, size_t cap,
                        const void *src, size_t len)
{
    switch (flags & (N2T_FLAG_COMPRESSED_LZ4 | N2T_FLAG_COMPRESSED_ZSTD)) {
    case 0:
        if (cap > N2T_MAX_PAYLOAD_LEN) cap = N2T_MAX_PAYLOAD_LEN;
        return copy_pixels(dst, cap, src, len);
    case N2T_FLAG_COMPRESSED_LZ4: return n2t_compress_lz4(dst, cap, src, len);
    case N2T_FLAG_COMPRESSED_ZSTD: return n2t_compress_zstd(dst, cap, src, len);
    default: return -EINVAL;
    }
}

int n2t_raster_decompress(uint16_t flags, void *dst, size_t max_out,
                          const void *src, size_t len)
{
    switch (flags & (N2T_FLAG_COMPRESSED_LZ4 | N2T_FLAG_COMPRESSED_ZSTD)) {
    case 0: return copy_pixels(dst, max_out, src, len);
    case N2T_FLAG_COMPRESSED_LZ4: return n2t_decompress_lz4(dst, max_out, src, len);
    case N2T_FLAG_COMPRESSED_ZSTD: return n2t_decompress_zstd(dst, max_out, src, len);
    default: return -EINVAL;
    }
}
