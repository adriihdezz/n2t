#ifndef N2T_COMPRESS_H
#define N2T_COMPRESS_H

#include "n2t_proto.h"

/* Return bytes produced or negative errno. Use disjoint buffers. NULL is
 * allowed for zero lengths. Input and output are limited to the protocol
 * maximum. Decompression rejects max_out above that limit. LZ4 reports
 * corrupt input and insufficient output space together as -EINVAL.
 * Zstd returns -EMSGSIZE for declared output above max_out and -ENOBUFS
 * when output of unknown size exceeds max_out during decompression.
 * Raster helpers operate on pixels only. Pass the checked stride * height
 * as max_out and verify the returned size before using decoded pixels. */
int n2t_compress_lz4(void *dst, size_t cap, const void *src, size_t len);
int n2t_decompress_lz4(void *dst, size_t max_out, const void *src, size_t len);
int n2t_compress_zstd(void *dst, size_t cap, const void *src, size_t len);
int n2t_compress_zstd_prefix(void *dst, size_t cap, const void *src, size_t len,
                             n2t_bytes prefix);
int n2t_decompress_zstd(void *dst, size_t max_out, const void *src, size_t len);
int n2t_decompress_zstd_prefix(void *dst, size_t max_out, const void *src, size_t len,
                               n2t_bytes prefix);
int n2t_raster_compress(uint16_t flags, void *dst, size_t cap,
                        const void *src, size_t len);
int n2t_raster_decompress(uint16_t flags, void *dst, size_t max_out,
                          const void *src, size_t len);

#endif
