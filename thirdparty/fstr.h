/* fstr.h - v0.1 - zlib licensed fast immutable strings & fuzzy pool - Hugo Coto Florez 2026

   To use this library, do this in *one* C/C++ file:
      #define INCLUDE_FSTR_IMPLEMENTATION
      #include "fstr.h"

   In other source files, just include the header normally:
      #include "fstr.h"

TABLE OF CONTENTS

  Table of Contents
  License
  Documentation
  Notes
  Credits

LICENSE

  Released under the zlib license.
  See end of file for detailed license information.

DOCUMENTATION

  The library has three types:

    Fast_Str
      An immutable, NUL-terminated C string (const char *) preceded by an
      8-byte header storing its exact byte length and big-endian 4-byte
      prefix. Can be passed directly to printf("%s"), strcmp, etc.

    Fast_Str_Pool
      An opaque collective container that owns a contiguous slab arena for
      string bytes and parallel Structure-of-Arrays (SoA) metadata
      (char_mask, size, ptr) for fast cache-friendly filtering and sorting.

    Fast_Str_Pattern
      An opaque compiled fuzzy search pattern (bit-parallel masks +
      char_mask). Compile once, reuse across any number of matches/pools.

  Single-string functions:

    fstr_from_cstr
      Allocates a standalone Fast_Str from a NUL-terminated C string.
      Free with fstr_free().

    fstr_from_memory
      Allocates a standalone Fast_Str from raw bytes (may contain NUL bytes;
      a trailing NUL is always appended). Free with fstr_free().

    fstr_clone
      Copies any Fast_Str (standalone or from a Fast_Str_Pool) into a new
      standalone Fast_Str that outlives the pool. Free with fstr_free().

    fstr_free
      Frees a standalone Fast_Str. Safe on NULL.
      NEVER call fstr_free() on a Fast_Str obtained from a Fast_Str_Pool.

    fstr_len
      Returns the byte length of a Fast_Str in O(1).

    fstr_cmp
      Compares two Fast_Str values by length first, then 4-byte prefix,
      then remaining bytes. Returns < 0, 0, or > 0.

  Pool functions:

    fstr_pool_create / fstr_pool_free
      Creates an empty Fast_Str_Pool / frees the pool and all strings it owns.

    fstr_pool_add_cstr / fstr_pool_add_memory / fstr_pool_add_fstr
      Copies bytes into the pool's slab arena, computes its 64-bit char_mask,
      and returns the stored Fast_Str (owned by the pool).

    fstr_pool_add_many_cstr / fstr_pool_add_many_memory / fstr_pool_add_many_fstr
      Batch-inserts n items, reserving metadata capacity up front.
      fstr_pool_add_many_memory takes parallel arrays (ptrs[i], sizes[i]).

    fstr_pool_len
      Returns the number of strings stored in the pool.

    fstr_pool_get
      Returns the Fast_Str at index (bounds-checked with assert).

    fstr_pool_data
      Returns a contiguous const Fast_Str * (const char *const *) view of
      all strings in the pool with zero copying. Valid until the pool is
      modified or freed.

    fstr_pool_sort
      Sorts the pool in-place using fstr_cmp, keeping internal metadata in sync.

  Fuzzy search functions:

    fstr_pattern_from_cstr / fstr_pattern_from_memory / fstr_pattern_from_fstr
      Compiles a pattern for fuzzy matching, filtering, and ranking.
      Free with fstr_pattern_free().

    fstr_pattern_free
      Frees a compiled Fast_Str_Pattern. Safe on NULL.

    fstr_match
      Aligns a compiled pattern against a single Fast_Str using affine-gap
      semi-global alignment (Gotoh DP, O(m) space). Allows arbitrary typos
      and cheap gaps between matched letters. Returns Fast_Str_Match
      { start, end, score }.

    fstr_pool_filter_fuzzy
      Scans the pool's contiguous char_mask array (8 masks per 64B cache line)
      followed by bit-parallel LCS in O(n * ceil(m / 64)) time. Returns a new
      owning Fast_Str_Pool containing copies of all entries where
      (pattern_len - lcs) <= max_errors. Free with fstr_pool_free().

    fstr_pool_sort_fuzzy
      Sorts the pool in-place by descending fstr_match() score, breaking ties
      with fstr_cmp().

NOTES

  * Standalone Fast_Str values are freed individually with fstr_free().
    Pool elements live inside the pool's slab arena and are freed together
    by fstr_pool_free(). Use fstr_clone() to detach an element from a pool.

  * Fast_Str_Pattern is immutable after creation and safe to share across
    threads for read-only calls (fstr_match, fstr_pool_filter_fuzzy).

  * Matching is byte-oriented and case-sensitive. The 64-bit char_mask folds
    ASCII A-Z onto a-z strictly as a sound lower-bound pre-filter (zero false
    negatives).

  * Scoring weights can be overridden before #define INCLUDE_FSTR_IMPLEMENTATION:
      FSTR_SCORE_MATCH      (default  64)
      FSTR_SCORE_CONSEC     (default  16)
      FSTR_SCORE_MISMATCH   (default -16)
      FSTR_SCORE_PAT_DEL    (default -16)
      FSTR_SCORE_GAP_OPEN   (default  -8, must be <= 0)
      FSTR_SCORE_GAP_EXTEND (default  -1, must be <= 0)

CREDITS

  Hugo Coto Florez -- design and implementation

*/

#ifndef FSTR_H_
#define FSTR_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include <stdint.h>

// Single immutable NUL-terminated string with an 8-byte inline header.
typedef const char *Fast_Str;

// Opaque collective pool (slab arena + SoA search metadata).
typedef struct Fast_Str_Pool Fast_Str_Pool;

// Opaque compiled fuzzy search pattern.
typedef struct Fast_Str_Pattern Fast_Str_Pattern;

// Result of fuzzy-matching a pattern against a single Fast_Str.
typedef struct Fast_Str_Match {
        uint32_t start; // Start byte offset in text
        uint32_t end;   // End byte offset in text (exclusive)
        int64_t score;  // Alignment score (higher is closer)
} Fast_Str_Match;

/* API
 *
 * See the DOCUMENTATION section above for details.
 */

// Single Fast_Str
Fast_Str fstr_from_cstr(const char *str);                  // Create standalone Fast_Str from C string
Fast_Str fstr_from_memory(const void *mem, uint32_t size); // Create standalone Fast_Str from raw bytes
Fast_Str fstr_clone(const Fast_Str s);                     // Clone any Fast_Str into a standalone copy
void fstr_free(Fast_Str s);                                // Free a standalone Fast_Str (never pool elements)
uint32_t fstr_len(const Fast_Str s);                       // Return byte length in O(1)
int fstr_cmp(const Fast_Str s0, const Fast_Str s1);        // Fast compare (size, 4B prefix, tail)

// Fast_Str_Pool
Fast_Str_Pool *fstr_pool_create(void);                                                                         // Create an empty pool
void fstr_pool_free(Fast_Str_Pool *pool);                                                                      // Free pool and all owned strings
Fast_Str fstr_pool_add_cstr(Fast_Str_Pool *pool, const char *str);                                             // Copy C string into pool
Fast_Str fstr_pool_add_memory(Fast_Str_Pool *pool, const void *mem, uint32_t size);                            // Copy bytes into pool
Fast_Str fstr_pool_add_fstr(Fast_Str_Pool *pool, const Fast_Str s);                                            // Copy Fast_Str into pool
void fstr_pool_add_many_cstr(Fast_Str_Pool *pool, const char *const *strs, size_t n);                          // Batch copy C strings
void fstr_pool_add_many_memory(Fast_Str_Pool *pool, const void *const *ptrs, const uint32_t *sizes, size_t n); // Batch copy byte slices
void fstr_pool_add_many_fstr(Fast_Str_Pool *pool, const Fast_Str *strs, size_t n);                             // Batch copy Fast_Strs
size_t fstr_pool_len(const Fast_Str_Pool *pool);                                                               // Number of strings in pool
Fast_Str fstr_pool_get(const Fast_Str_Pool *pool, size_t index);                                               // Bounds-checked element access
const Fast_Str *fstr_pool_data(const Fast_Str_Pool *pool);                                                     // Contiguous const char *const * view (zero-copy)
void fstr_pool_sort(Fast_Str_Pool *pool);                                                                      // Sort pool in-place using fstr_cmp

// Fuzzy matching
Fast_Str_Pattern *fstr_pattern_from_cstr(const char *str);                                                          // Compile pattern from C string
Fast_Str_Pattern *fstr_pattern_from_memory(const void *mem, uint32_t size);                                         // Compile pattern from raw bytes
Fast_Str_Pattern *fstr_pattern_from_fstr(const Fast_Str s);                                                         // Compile pattern from Fast_Str
void fstr_pattern_free(Fast_Str_Pattern *pat);                                                                      // Free compiled pattern
Fast_Str_Match fstr_match(const Fast_Str_Pattern *pat, const Fast_Str text);                                        // Affine-gap fuzzy match on one Fast_Str
Fast_Str_Pool *fstr_pool_filter_fuzzy(const Fast_Str_Pattern *pat, const Fast_Str_Pool *pool, uint32_t max_errors); // Return new pool of matching entries
void fstr_pool_sort_fuzzy(const Fast_Str_Pattern *pat, Fast_Str_Pool *pool);                                        // Sort pool in-place by fuzzy score

#if defined(INCLUDE_FSTR_IMPLEMENTATION)

#include <assert.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#ifndef FSTR_SCORE_MATCH
#define FSTR_SCORE_MATCH 64
#endif
#ifndef FSTR_SCORE_CONSEC
#define FSTR_SCORE_CONSEC 16
#endif
#ifndef FSTR_SCORE_MISMATCH
#define FSTR_SCORE_MISMATCH (-16)
#endif
#ifndef FSTR_SCORE_PAT_DEL
#define FSTR_SCORE_PAT_DEL (-16)
#endif
#ifndef FSTR_SCORE_GAP_OPEN
#define FSTR_SCORE_GAP_OPEN (-8)
#endif
#ifndef FSTR_SCORE_GAP_EXTEND
#define FSTR_SCORE_GAP_EXTEND (-1)
#endif
#if (FSTR_SCORE_GAP_OPEN > 0) || (FSTR_SCORE_GAP_EXTEND > 0)
#error "FSTR_SCORE_GAP_OPEN and FSTR_SCORE_GAP_EXTEND must be <= 0"
#endif

#define FSTR_SLAB_DEFAULT_CAP_ (64 * 1024)
#define FSTR_NEG_INF_ (INT64_MIN / 2)
#define FSTR_STACK_BLOCKS_ 4
#define FSTR_STACK_M_ 256

typedef struct fstr_header_ {
        uint32_t size;
        uint32_t prefix_be32;
} fstr_header_;

typedef struct fstr_slab_ {
        struct fstr_slab_ *next;
        size_t used;
        size_t cap;
} fstr_slab_;

struct Fast_Str_Pool {
        fstr_slab_ *slabs;
        uint64_t *masks;
        uint32_t *sizes;
        Fast_Str *strs;
        size_t len;
        size_t cap;
};

struct Fast_Str_Pattern {
        Fast_Str pattern;
        uint32_t m;
        uint64_t char_mask;
        uint32_t bit_weight[64];
        uint8_t has_dups;
        size_t blocks;
        uint64_t *peq; // [256 * blocks], contiguous per byte
};

static inline void
fstr_die_if_(int cond)
{
        if (cond) abort();
}

static void *
fstr_xmalloc_(size_t size)
{
        void *p = malloc(size);
        if (p == NULL && size > 0) abort();
        return p;
}

static void *
fstr_xcalloc_(size_t count, size_t size)
{
        void *p = calloc(count, size);
        if (p == NULL && count > 0 && size > 0) abort();
        return p;
}

static void *
fstr_xrealloc_(void *ptr, size_t size)
{
        void *p = realloc(ptr, size);
        if (p == NULL && size > 0) abort();
        return p;
}

static void *
fstr_xmalloc_array_(size_t count, size_t elem_size)
{
        if (elem_size > 0 && count > SIZE_MAX / elem_size) abort();
        return fstr_xmalloc_(count * elem_size);
}

static void *
fstr_xrealloc_array_(void *ptr, size_t count, size_t elem_size)
{
        if (elem_size > 0 && count > SIZE_MAX / elem_size) abort();
        return fstr_xrealloc_(ptr, count * elem_size);
}

static inline uint32_t
fstr_popcount64_(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
        return (uint32_t) __builtin_popcountll(x);
#else
        x -= (x >> 1) & 0x5555555555555555ULL;
        x = (x & 0x3333333333333333ULL) + ((x >> 2) & 0x3333333333333333ULL);
        x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0fULL;
        return (uint32_t) ((x * 0x0101010101010101ULL) >> 56);
#endif
}

static inline uint32_t
fstr_ctz64_(uint64_t x)
{
#if defined(__GNUC__) || defined(__clang__)
        return (uint32_t) __builtin_ctzll(x);
#else
        return fstr_popcount64_((x & (~x + 1ULL)) - 1ULL);
#endif
}

// Maps bytes into 0..63: a-z/A-Z -> 0..25, 0-9 -> 26..35, remaining bytes -> 36..63.
static const uint8_t fstr_mask_bit_[256] = {
        36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51,
        52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 36, 37, 38, 39,
        40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
        26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 38, 39, 40, 41, 42, 43,
        44,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14,
        15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 43, 44, 45, 46, 47,
        48,  0,  1,  2,  3,  4,  5,  6,  7,  8,  9, 10, 11, 12, 13, 14,
        15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 47, 48, 49, 50, 51,
        52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 36, 37, 38, 39,
        40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55,
        56, 57, 58, 59, 60, 61, 62, 63, 36, 37, 38, 39, 40, 41, 42, 43,
        44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59,
        60, 61, 62, 63, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47,
        48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
        36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 50, 51,
        52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 36, 37, 38, 39,
};

static inline uint32_t
fstr_prefix_be32_(const void *mem, uint32_t size)
{
        uint8_t buf[4] = { 0, 0, 0, 0 };
        uint32_t k     = size < 4 ? size : 4;
        if (k > 0) memcpy(buf, mem, k);
        return ((uint32_t) buf[0] << 24) |
               ((uint32_t) buf[1] << 16) |
               ((uint32_t) buf[2] << 8) |
               ((uint32_t) buf[3]);
}

// --- Single Fast_Str ---

Fast_Str
fstr_from_memory(const void *mem, uint32_t size)
{
        assert(mem != NULL);
        size_t sz = (size_t) size;
        fstr_die_if_(size >= UINT32_MAX || sz > SIZE_MAX - sizeof(fstr_header_) - 1);
        fstr_header_ *hdr = (fstr_header_ *) fstr_xmalloc_(sizeof(fstr_header_) + sz + 1);
        hdr->size         = size;
        hdr->prefix_be32  = fstr_prefix_be32_(mem, size);
        char *content     = (char *) &hdr[1];
        if (size > 0) memcpy(content, mem, size);
        content[size] = '\0';
        return content;
}

Fast_Str
fstr_from_cstr(const char *str)
{
        assert(str != NULL);
        size_t len = strlen(str);
        fstr_die_if_(len >= UINT32_MAX);
        return fstr_from_memory(str, (uint32_t) len);
}

Fast_Str
fstr_clone(const Fast_Str s)
{
        assert(s != NULL);
        return fstr_from_memory(s, fstr_len(s));
}

void
fstr_free(Fast_Str s)
{
        if (s != NULL) free((void *) &((const fstr_header_ *) s)[-1]);
}

uint32_t
fstr_len(const Fast_Str s)
{
        assert(s != NULL);
        return ((const fstr_header_ *) s)[-1].size;
}

int
fstr_cmp(const Fast_Str s0, const Fast_Str s1)
{
        const fstr_header_ *s0h = &((const fstr_header_ *) s0)[-1];
        const fstr_header_ *s1h = &((const fstr_header_ *) s1)[-1];
        if (s0h->size != s1h->size) {
                return (s0h->size > s1h->size) - (s0h->size < s1h->size);
        }
        if (s0h->prefix_be32 != s1h->prefix_be32) {
                return (s0h->prefix_be32 > s1h->prefix_be32) -
                       (s0h->prefix_be32 < s1h->prefix_be32);
        }
        if (s0h->size <= 4) return 0;
        return memcmp(s0 + 4, s1 + 4, s0h->size - 4);
}

// --- Fast_Str_Pool ---

Fast_Str_Pool *
fstr_pool_create(void)
{
        return (Fast_Str_Pool *) fstr_xcalloc_(1, sizeof(Fast_Str_Pool));
}

void
fstr_pool_free(Fast_Str_Pool *pool)
{
        if (pool == NULL) return;
        fstr_slab_ *slab = pool->slabs;
        while (slab != NULL) {
                fstr_slab_ *next = slab->next;
                free(slab);
                slab = next;
        }
        free(pool->masks);
        free(pool->sizes);
        free(pool->strs);
        free(pool);
}

static void
fstr_pool_reserve_(Fast_Str_Pool *pool, size_t need)
{
        if (need <= pool->cap) return;
        size_t new_cap = pool->cap ? pool->cap : 64;
        while (new_cap < need) {
                fstr_die_if_(new_cap > SIZE_MAX / 2);
                new_cap *= 2;
        }
        uint64_t *new_masks = (uint64_t *) fstr_xrealloc_array_(pool->masks, new_cap, sizeof(*new_masks));
        pool->masks         = new_masks;
        uint32_t *new_sizes = (uint32_t *) fstr_xrealloc_array_(pool->sizes, new_cap, sizeof(*new_sizes));
        pool->sizes         = new_sizes;
        Fast_Str *new_strs  = (Fast_Str *) fstr_xrealloc_array_(pool->strs, new_cap, sizeof(*new_strs));
        pool->strs          = new_strs;
        pool->cap           = new_cap;
}

static Fast_Str
fstr_pool_alloc_str_(Fast_Str_Pool *pool, const void *mem, uint32_t size)
{
        fstr_die_if_(size >= UINT32_MAX - 3);
        size_t aligned_payload = ((size_t) size + 1 + 3) & ~(size_t) 3;
        fstr_die_if_(aligned_payload > SIZE_MAX - sizeof(fstr_header_));
        size_t slot_bytes = sizeof(fstr_header_) + aligned_payload;

        fstr_slab_ *slab = pool->slabs;
        if (slab == NULL || slab->cap - slab->used < slot_bytes) {
                size_t cap = slot_bytes > FSTR_SLAB_DEFAULT_CAP_ ? slot_bytes : FSTR_SLAB_DEFAULT_CAP_;
                fstr_die_if_(cap > SIZE_MAX - sizeof(fstr_slab_));
                slab        = (fstr_slab_ *) fstr_xmalloc_(sizeof(fstr_slab_) + cap);
                slab->next  = pool->slabs;
                slab->used  = 0;
                slab->cap   = cap;
                pool->slabs = slab;
        }

        fstr_header_ *hdr = (fstr_header_ *) ((char *) &slab[1] + slab->used);
        slab->used += slot_bytes;

        hdr->size        = size;
        hdr->prefix_be32 = fstr_prefix_be32_(mem, size);
        char *content    = (char *) &hdr[1];
        if (size > 0) memcpy(content, mem, size);
        content[size] = '\0';
        return content;
}

static Fast_Str
fstr_pool_add_with_mask_(Fast_Str_Pool *pool, const void *mem, uint32_t size, uint64_t mask)
{
        fstr_pool_reserve_(pool, pool->len + 1);
        Fast_Str s       = fstr_pool_alloc_str_(pool, mem, size);
        size_t idx       = pool->len++;
        pool->masks[idx] = mask;
        pool->sizes[idx] = size;
        pool->strs[idx]  = s;
        return s;
}

Fast_Str
fstr_pool_add_memory(Fast_Str_Pool *pool, const void *mem, uint32_t size)
{
        assert(pool != NULL);
        assert(mem != NULL);
        const unsigned char *src = (const unsigned char *) mem;
        uint64_t mask            = 0;
        for (uint32_t i = 0; i < size; i++) {
                mask |= 1ULL << fstr_mask_bit_[src[i]];
        }
        return fstr_pool_add_with_mask_(pool, mem, size, mask);
}

Fast_Str
fstr_pool_add_cstr(Fast_Str_Pool *pool, const char *str)
{
        assert(str != NULL);
        size_t len = strlen(str);
        fstr_die_if_(len >= UINT32_MAX - 3);
        return fstr_pool_add_memory(pool, str, (uint32_t) len);
}

Fast_Str
fstr_pool_add_fstr(Fast_Str_Pool *pool, const Fast_Str s)
{
        assert(s != NULL);
        return fstr_pool_add_memory(pool, s, fstr_len(s));
}

static inline int
fstr_ptr_in_range_(const void *p, const void *base, size_t bytes)
{
        uintptr_t addr = (uintptr_t) p;
        uintptr_t lo   = (uintptr_t) base;
        return base != NULL && addr >= lo && addr < lo + bytes;
}

void
fstr_pool_add_many_memory(Fast_Str_Pool *pool, const void *const *ptrs,
                          const uint32_t *sizes, size_t n)
{
        assert(pool != NULL);
        if (n == 0) return;
        assert(ptrs != NULL && sizes != NULL);
        fstr_die_if_(n > SIZE_MAX - pool->len);

        int ptrs_aliased  = fstr_ptr_in_range_(ptrs, pool->strs, pool->len * sizeof(*pool->strs));
        int sizes_aliased = fstr_ptr_in_range_(sizes, pool->sizes, pool->len * sizeof(*pool->sizes));
        size_t ptrs_off   = ptrs_aliased
                                    ? ((uintptr_t) ptrs - (uintptr_t) pool->strs) / sizeof(*pool->strs)
                                    : 0;
        size_t sizes_off  = sizes_aliased ? (size_t) (sizes - pool->sizes) : 0;

        fstr_pool_reserve_(pool, pool->len + n);
        if (sizes_aliased) sizes = pool->sizes + sizes_off;

        if (ptrs_aliased) {
                for (size_t i = 0; i < n; i++) {
                        fstr_pool_add_memory(pool, (const void *) pool->strs[ptrs_off + i], sizes[i]);
                }
        } else {
                for (size_t i = 0; i < n; i++) {
                        fstr_pool_add_memory(pool, ptrs[i], sizes[i]);
                }
        }
}

void
fstr_pool_add_many_cstr(Fast_Str_Pool *pool, const char *const *strs, size_t n)
{
        assert(pool != NULL);
        if (n == 0) return;
        assert(strs != NULL);
        fstr_die_if_(n > SIZE_MAX - pool->len);

        int aliased = fstr_ptr_in_range_(strs, pool->strs, pool->len * sizeof(*pool->strs));
        size_t off  = aliased ? (size_t) (strs - pool->strs) : 0;

        fstr_pool_reserve_(pool, pool->len + n);
        if (aliased) strs = pool->strs + off;

        for (size_t i = 0; i < n; i++) {
                fstr_pool_add_cstr(pool, strs[i]);
        }
}

void
fstr_pool_add_many_fstr(Fast_Str_Pool *pool, const Fast_Str *strs, size_t n)
{
        assert(pool != NULL);
        if (n == 0) return;
        assert(strs != NULL);
        fstr_die_if_(n > SIZE_MAX - pool->len);

        int aliased = fstr_ptr_in_range_(strs, pool->strs, pool->len * sizeof(*pool->strs));
        size_t off  = aliased ? (size_t) (strs - pool->strs) : 0;

        fstr_pool_reserve_(pool, pool->len + n);
        if (aliased) strs = pool->strs + off;

        for (size_t i = 0; i < n; i++) {
                fstr_pool_add_fstr(pool, strs[i]);
        }
}

size_t
fstr_pool_len(const Fast_Str_Pool *pool)
{
        assert(pool != NULL);
        return pool->len;
}

Fast_Str
fstr_pool_get(const Fast_Str_Pool *pool, size_t index)
{
        assert(pool != NULL);
        assert(index < pool->len);
        return pool->strs[index];
}

const Fast_Str *
fstr_pool_data(const Fast_Str_Pool *pool)
{
        assert(pool != NULL);
        return pool->strs;
}

static void
fstr_pool_reorder_(Fast_Str_Pool *pool, const size_t *order)
{
        size_t n            = pool->len;
        uint64_t *new_masks = (uint64_t *) fstr_xmalloc_array_(pool->cap, sizeof(*new_masks));
        uint32_t *new_sizes = (uint32_t *) fstr_xmalloc_array_(pool->cap, sizeof(*new_sizes));
        Fast_Str *new_strs  = (Fast_Str *) fstr_xmalloc_array_(pool->cap, sizeof(*new_strs));

        for (size_t i = 0; i < n; i++) {
                size_t src   = order[i];
                new_masks[i] = pool->masks[src];
                new_sizes[i] = pool->sizes[src];
                new_strs[i]  = pool->strs[src];
        }

        free(pool->masks);
        free(pool->sizes);
        free(pool->strs);
        pool->masks = new_masks;
        pool->sizes = new_sizes;
        pool->strs  = new_strs;
}

typedef struct fstr_sort_entry_ {
        Fast_Str str;
        size_t idx;
} fstr_sort_entry_;

static int
fstr_cmp_sort_entry_(const void *a, const void *b)
{
        const fstr_sort_entry_ *ea = (const fstr_sort_entry_ *) a;
        const fstr_sort_entry_ *eb = (const fstr_sort_entry_ *) b;
        return fstr_cmp(ea->str, eb->str);
}

void
fstr_pool_sort(Fast_Str_Pool *pool)
{
        assert(pool != NULL);
        size_t n = pool->len;
        if (n <= 1) return;

        fstr_sort_entry_ *entries = (fstr_sort_entry_ *) fstr_xmalloc_array_(n, sizeof(*entries));
        size_t *order             = (size_t *) fstr_xmalloc_array_(n, sizeof(*order));

        for (size_t i = 0; i < n; i++) {
                entries[i].str = pool->strs[i];
                entries[i].idx = i;
        }

        qsort(entries, n, sizeof(*entries), fstr_cmp_sort_entry_);

        for (size_t i = 0; i < n; i++)
                order[i] = entries[i].idx;
        fstr_pool_reorder_(pool, order);

        free(order);
        free(entries);
}

// --- Fuzzy matching ---

static inline uint64_t
fstr_i64_abs_(int64_t x)
{
        return x < 0 ? (uint64_t) (-(x + 1)) + 1ULL : (uint64_t) x;
}

static inline void
fstr_check_score_bounds_(uint32_t m, uint32_t n)
{
        uint64_t m_abs = fstr_i64_abs_(FSTR_SCORE_MATCH);
        uint64_t c_abs = fstr_i64_abs_(FSTR_SCORE_CONSEC);
        if (m_abs > UINT64_MAX - c_abs) abort();
        uint64_t pat_step = m_abs + c_abs;
        uint64_t mis_abs  = fstr_i64_abs_(FSTR_SCORE_MISMATCH);
        uint64_t del_abs  = fstr_i64_abs_(FSTR_SCORE_PAT_DEL);
        if (mis_abs > pat_step) pat_step = mis_abs;
        if (del_abs > pat_step) pat_step = del_abs;

        uint64_t gap_step = fstr_i64_abs_(FSTR_SCORE_GAP_OPEN);
        uint64_t ge_abs   = fstr_i64_abs_(FSTR_SCORE_GAP_EXTEND);
        if (ge_abs > gap_step) gap_step = ge_abs;

        uint64_t limit     = (uint64_t) (INT64_MAX / 4);
        uint64_t pat_bound = 0;
        if (pat_step > 0) {
                if ((uint64_t) m > limit / pat_step) abort();
                pat_bound = (uint64_t) m * pat_step;
        }
        if (gap_step > 0) {
                if ((uint64_t) n > (limit - pat_bound) / gap_step) abort();
        }
}

Fast_Str_Pattern *
fstr_pattern_from_memory(const void *mem, uint32_t size)
{
        assert(mem != NULL);
        fstr_die_if_(size >= UINT32_MAX);
        fstr_check_score_bounds_(size, 0);

        size_t blocks         = size == 0 ? 0 : ((size_t) size + 63) / 64;
        Fast_Str_Pattern *pat = (Fast_Str_Pattern *) fstr_xcalloc_(1, sizeof(*pat));
        pat->pattern          = fstr_from_memory(mem, size);
        pat->m                = size;
        pat->blocks           = blocks;

        if (blocks == 0) return pat;

        fstr_die_if_(blocks > SIZE_MAX / (256 * sizeof(uint64_t)));
        pat->peq = (uint64_t *) fstr_xcalloc_(256 * blocks, sizeof(uint64_t));

        const unsigned char *p = (const unsigned char *) mem;
        for (uint32_t i = 0; i < size; i++) {
                uint8_t mb = fstr_mask_bit_[p[i]];
                pat->char_mask |= 1ULL << mb;
                if (++pat->bit_weight[mb] > 1) pat->has_dups = 1;
                size_t b = i / 64;
                pat->peq[(size_t) p[i] * blocks + b] |= 1ULL << (i & 63);
        }

        return pat;
}

Fast_Str_Pattern *
fstr_pattern_from_cstr(const char *str)
{
        assert(str != NULL);
        size_t len = strlen(str);
        fstr_die_if_(len >= UINT32_MAX);
        return fstr_pattern_from_memory(str, (uint32_t) len);
}

Fast_Str_Pattern *
fstr_pattern_from_fstr(const Fast_Str s)
{
        assert(s != NULL);
        return fstr_pattern_from_memory(s, fstr_len(s));
}

void
fstr_pattern_free(Fast_Str_Pattern *pat)
{
        if (pat == NULL) return;
        fstr_free(pat->pattern);
        free(pat->peq);
        free(pat);
}

static uint32_t
fstr_lcs_(const Fast_Str_Pattern *pat, const Fast_Str text, uint32_t n)
{
        uint32_t m = pat->m;
        if (m == 0 || n == 0) return 0;

        uint64_t last_mask = (m & 63) ? ((1ULL << (m & 63)) - 1) : ~0ULL;

        if (pat->blocks == 1) {
                const uint64_t *peq = pat->peq;
                uint64_t s          = ~0ULL;
                for (uint32_t j = 0; j < n; j++) {
                        uint64_t u = s & peq[(unsigned char) text[j]];
                        s          = (s + u) | (s ^ u);
                }
                return fstr_popcount64_((~s) & last_mask);
        }

        size_t blocks = pat->blocks;
        uint64_t s_stack[FSTR_STACK_BLOCKS_];
        uint64_t *s = blocks <= FSTR_STACK_BLOCKS_
                              ? s_stack
                              : (uint64_t *) fstr_xmalloc_array_(blocks, sizeof(*s));
        memset(s, 0xff, blocks * sizeof(*s));

        for (uint32_t j = 0; j < n; j++) {
                const uint64_t *row = pat->peq + (size_t) (unsigned char) text[j] * blocks;
                uint64_t carry      = 0;
                for (size_t b = 0; b < blocks; b++) {
                        uint64_t sb   = s[b];
                        uint64_t u    = sb & row[b];
                        uint64_t sum1 = sb + u;
                        uint64_t c1   = sum1 < sb;
                        uint64_t sum2 = sum1 + carry;
                        uint64_t c2   = sum2 < sum1;
                        s[b]          = sum2 | (sb ^ u);
                        carry         = c1 | c2;
                }
        }

        uint32_t lcs = 0;
        for (size_t b = 0; b + 1 < blocks; b++) {
                lcs += fstr_popcount64_(~s[b]);
        }
        lcs += fstr_popcount64_((~s[blocks - 1]) & last_mask);

        if (blocks > FSTR_STACK_BLOCKS_) free(s);
        return lcs;
}

#define FSTR_EXACT_SHORTCUT_OK_                                                 \
        ((FSTR_SCORE_MATCH >= 0) && (FSTR_SCORE_CONSEC >= 0) &&                 \
         (FSTR_SCORE_MISMATCH <= FSTR_SCORE_MATCH) && (FSTR_SCORE_PAT_DEL <= 0) && \
         (FSTR_SCORE_GAP_OPEN <= 0) && (FSTR_SCORE_GAP_EXTEND <= 0))

// NOTE: Scoring DP is intentionally duplicated between fstr_match() (tracks [start, end)
// + score) and fstr_score_() (score-only hot path for fstr_pool_sort_fuzzy()).
// Three mutually disjoint states at (i, j):
//   md[i] = ends with exact match p[i-1] == text[j]
//   nm[i] = ends with mismatch or pattern deletion (not a match, not a text gap)
//   g[i]  = ends with an open text gap skipping text[j]
// Any change to the recurrence or weights here MUST be mirrored in fstr_score_().
Fast_Str_Match
fstr_match(const Fast_Str_Pattern *pat, const Fast_Str text)
{
        assert(pat != NULL);
        assert(text != NULL);

        Fast_Str_Match res = { 0, 0, 0 };
        uint32_t m         = pat->m;
        uint32_t n         = fstr_len(text);
        fstr_check_score_bounds_(m, n);
        if (m == 0) return res;
        if (n == 0) {
                res.score = (int64_t) m * FSTR_SCORE_PAT_DEL;
                return res;
        }

#if FSTR_EXACT_SHORTCUT_OK_
        if (fstr_cmp(pat->pattern, text) == 0) {
                res.start = 0;
                res.end   = m;
                res.score = (int64_t) m * FSTR_SCORE_MATCH +
                            (int64_t) (m - 1) * FSTR_SCORE_CONSEC;
                return res;
        }
#endif

        int64_t md_stack[FSTR_STACK_M_ + 1];
        int64_t nm_stack[FSTR_STACK_M_ + 1];
        int64_t g_stack[FSTR_STACK_M_ + 1];
        uint32_t ms_stack[FSTR_STACK_M_ + 1];
        uint32_t ns_stack[FSTR_STACK_M_ + 1];
        uint32_t gs_stack[FSTR_STACK_M_ + 1];

        size_t len   = (size_t) m + 1;
        int64_t *md  = m <= FSTR_STACK_M_ ? md_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*md));
        int64_t *nm  = m <= FSTR_STACK_M_ ? nm_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*nm));
        int64_t *g   = m <= FSTR_STACK_M_ ? g_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*g));
        uint32_t *ms = m <= FSTR_STACK_M_ ? ms_stack : (uint32_t *) fstr_xmalloc_array_(len, sizeof(*ms));
        uint32_t *ns = m <= FSTR_STACK_M_ ? ns_stack : (uint32_t *) fstr_xmalloc_array_(len, sizeof(*ns));
        uint32_t *gs = m <= FSTR_STACK_M_ ? gs_stack : (uint32_t *) fstr_xmalloc_array_(len, sizeof(*gs));

        md[0] = FSTR_NEG_INF_;
        nm[0] = 0;
        g[0]  = FSTR_NEG_INF_;
        ms[0] = 0;
        ns[0] = 0;
        gs[0] = 0;
        for (uint32_t i = 1; i <= m; i++) {
                md[i] = FSTR_NEG_INF_;
                nm[i] = (int64_t) i * FSTR_SCORE_PAT_DEL;
                g[i]  = FSTR_NEG_INF_;
                ms[i] = 0;
                ns[i] = 0;
                gs[i] = 0;
        }

        const char *p       = pat->pattern;
        int64_t best_score  = nm[m];
        uint32_t best_start = 0;
        uint32_t best_end   = 0;

        for (uint32_t j = 0; j < n; j++) {
                char tc          = text[j];
                int64_t prev_m   = FSTR_NEG_INF_;
                uint32_t prev_ms = j;
                int64_t prev_nm  = 0;
                uint32_t prev_ns = j;
                int64_t prev_g   = FSTR_NEG_INF_;
                uint32_t prev_gs = j;

                for (uint32_t i = 1; i <= m; i++) {
                        int64_t old_m   = md[i];
                        uint32_t old_ms = ms[i];
                        int64_t old_nm  = nm[i];
                        uint32_t old_ns = ns[i];
                        int64_t old_g   = g[i];
                        uint32_t old_gs = gs[i];

                        // 1) Text gap: open ONLY from non-gap (old_m / old_nm), or extend old_g.
                        int64_t nongap   = old_m;
                        uint32_t nongap_s = old_ms;
                        if (old_nm > nongap) {
                                nongap   = old_nm;
                                nongap_s = old_ns;
                        }
                        int64_t open_g = nongap > FSTR_NEG_INF_ ? nongap + FSTR_SCORE_GAP_OPEN : FSTR_NEG_INF_;
                        int64_t ext_g  = old_g > FSTR_NEG_INF_ ? old_g + FSTR_SCORE_GAP_EXTEND : FSTR_NEG_INF_;
                        if (open_g >= ext_g) {
                                g[i]  = open_g;
                                gs[i] = nongap_s;
                        } else {
                                g[i]  = ext_g;
                                gs[i] = old_gs;
                        }

                        // 2) Exact match md[i] vs mismatch candidate for nm[i].
                        int64_t mis    = FSTR_NEG_INF_;
                        uint32_t mis_s = prev_ns;
                        if (p[i - 1] == tc) {
                                int64_t nonmatch   = prev_nm;
                                uint32_t nonmatch_s = prev_ns;
                                if (prev_g > nonmatch) {
                                        nonmatch   = prev_g;
                                        nonmatch_s = prev_gs;
                                }
                                int64_t non_consec = nonmatch > FSTR_NEG_INF_
                                                             ? nonmatch + FSTR_SCORE_MATCH
                                                             : FSTR_NEG_INF_;
                                int64_t consec     = prev_m > FSTR_NEG_INF_
                                                             ? prev_m + FSTR_SCORE_MATCH + FSTR_SCORE_CONSEC
                                                             : FSTR_NEG_INF_;
                                if (consec >= non_consec) {
                                        md[i] = consec;
                                        ms[i] = prev_ms;
                                } else {
                                        md[i] = non_consec;
                                        ms[i] = nonmatch_s;
                                }
                        } else {
                                md[i] = FSTR_NEG_INF_;
                                ms[i] = prev_ns;
                                int64_t prev_any   = prev_m;
                                uint32_t prev_anys = prev_ms;
                                if (prev_nm > prev_any) {
                                        prev_any  = prev_nm;
                                        prev_anys = prev_ns;
                                }
                                if (prev_g > prev_any) {
                                        prev_any  = prev_g;
                                        prev_anys = prev_gs;
                                }
                                if (prev_any > FSTR_NEG_INF_) {
                                        mis   = prev_any + FSTR_SCORE_MISMATCH;
                                        mis_s = prev_anys;
                                }
                        }

                        // 3) Pattern deletion candidate for nm[i] (from any state at i - 1).
                        int64_t up_any   = md[i - 1];
                        uint32_t up_anys = ms[i - 1];
                        if (nm[i - 1] > up_any) {
                                up_any  = nm[i - 1];
                                up_anys = ns[i - 1];
                        }
                        if (g[i - 1] > up_any) {
                                up_any  = g[i - 1];
                                up_anys = gs[i - 1];
                        }
                        int64_t del    = up_any > FSTR_NEG_INF_ ? up_any + FSTR_SCORE_PAT_DEL : FSTR_NEG_INF_;
                        uint32_t del_s = (i == 1) ? j + 1 : up_anys;

                        if (del > mis) {
                                nm[i] = del;
                                ns[i] = del_s;
                        } else {
                                nm[i] = mis;
                                ns[i] = mis_s;
                        }

                        prev_m  = old_m;
                        prev_ms = old_ms;
                        prev_nm = old_nm;
                        prev_ns = old_ns;
                        prev_g  = old_g;
                        prev_gs = old_gs;
                }

                int64_t col_best   = md[m];
                uint32_t col_start = ms[m];
                if (nm[m] > col_best) {
                        col_best  = nm[m];
                        col_start = ns[m];
                }
                if (g[m] > col_best) {
                        col_best  = g[m];
                        col_start = gs[m];
                }
                if (col_best > best_score) {
                        best_score = col_best;
                        best_start = col_start;
                        best_end   = j + 1;
                }
        }

        if (m > FSTR_STACK_M_) {
                free(md);
                free(nm);
                free(g);
                free(ms);
                free(ns);
                free(gs);
        }

        res.start = best_start;
        res.end   = best_end;
        res.score = best_score;
        return res;
}

// NOTE: Score-only duplicate of fstr_match() without ms[]/ns[]/gs[] range tracking, used
// by fstr_pool_sort_fuzzy(). Any change to the recurrence or weights here MUST be mirrored
// in fstr_match().
static int64_t
fstr_score_(const Fast_Str_Pattern *pat, const Fast_Str text, uint32_t n)
{
        uint32_t m = pat->m;
        fstr_check_score_bounds_(m, n);
        if (m == 0) return 0;
        if (n == 0) return (int64_t) m * FSTR_SCORE_PAT_DEL;

#if FSTR_EXACT_SHORTCUT_OK_
        if (fstr_cmp(pat->pattern, text) == 0) {
                return (int64_t) m * FSTR_SCORE_MATCH +
                       (int64_t) (m - 1) * FSTR_SCORE_CONSEC;
        }
#endif

        int64_t md_stack[FSTR_STACK_M_ + 1];
        int64_t nm_stack[FSTR_STACK_M_ + 1];
        int64_t g_stack[FSTR_STACK_M_ + 1];

        size_t len  = (size_t) m + 1;
        int64_t *md = m <= FSTR_STACK_M_ ? md_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*md));
        int64_t *nm = m <= FSTR_STACK_M_ ? nm_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*nm));
        int64_t *g  = m <= FSTR_STACK_M_ ? g_stack : (int64_t *) fstr_xmalloc_array_(len, sizeof(*g));

        md[0] = FSTR_NEG_INF_;
        nm[0] = 0;
        g[0]  = FSTR_NEG_INF_;
        for (uint32_t i = 1; i <= m; i++) {
                md[i] = FSTR_NEG_INF_;
                nm[i] = (int64_t) i * FSTR_SCORE_PAT_DEL;
                g[i]  = FSTR_NEG_INF_;
        }

        const char *p      = pat->pattern;
        int64_t best_score = nm[m];

        for (uint32_t j = 0; j < n; j++) {
                char tc         = text[j];
                int64_t prev_m  = FSTR_NEG_INF_;
                int64_t prev_nm = 0;
                int64_t prev_g  = FSTR_NEG_INF_;

                for (uint32_t i = 1; i <= m; i++) {
                        int64_t old_m  = md[i];
                        int64_t old_nm = nm[i];
                        int64_t old_g  = g[i];

                        // 1) Text gap: open ONLY from non-gap (old_m / old_nm), or extend old_g.
                        int64_t nongap = old_m >= old_nm ? old_m : old_nm;
                        int64_t open_g = nongap > FSTR_NEG_INF_ ? nongap + FSTR_SCORE_GAP_OPEN : FSTR_NEG_INF_;
                        int64_t ext_g  = old_g > FSTR_NEG_INF_ ? old_g + FSTR_SCORE_GAP_EXTEND : FSTR_NEG_INF_;
                        g[i]           = open_g >= ext_g ? open_g : ext_g;

                        // 2) Exact match md[i] vs mismatch candidate for nm[i].
                        int64_t mis = FSTR_NEG_INF_;
                        if (p[i - 1] == tc) {
                                int64_t nonmatch   = prev_nm >= prev_g ? prev_nm : prev_g;
                                int64_t non_consec = nonmatch > FSTR_NEG_INF_
                                                             ? nonmatch + FSTR_SCORE_MATCH
                                                             : FSTR_NEG_INF_;
                                int64_t consec     = prev_m > FSTR_NEG_INF_
                                                             ? prev_m + FSTR_SCORE_MATCH + FSTR_SCORE_CONSEC
                                                             : FSTR_NEG_INF_;
                                md[i] = consec >= non_consec ? consec : non_consec;
                        } else {
                                md[i]            = FSTR_NEG_INF_;
                                int64_t prev_any = prev_m >= prev_nm ? prev_m : prev_nm;
                                if (prev_g > prev_any) prev_any = prev_g;
                                if (prev_any > FSTR_NEG_INF_) mis = prev_any + FSTR_SCORE_MISMATCH;
                        }

                        // 3) Pattern deletion candidate for nm[i] (from any state at i - 1).
                        int64_t up_any = md[i - 1] >= nm[i - 1] ? md[i - 1] : nm[i - 1];
                        if (g[i - 1] > up_any) up_any = g[i - 1];
                        int64_t del = up_any > FSTR_NEG_INF_ ? up_any + FSTR_SCORE_PAT_DEL : FSTR_NEG_INF_;

                        nm[i]   = del > mis ? del : mis;
                        prev_m  = old_m;
                        prev_nm = old_nm;
                        prev_g  = old_g;
                }

                int64_t col_best = md[m] >= nm[m] ? md[m] : nm[m];
                if (g[m] > col_best) col_best = g[m];
                if (col_best > best_score) best_score = col_best;
        }

        if (m > FSTR_STACK_M_) {
                free(md);
                free(nm);
                free(g);
        }

        return best_score;
}

Fast_Str_Pool *
fstr_pool_filter_fuzzy(const Fast_Str_Pattern *pat, const Fast_Str_Pool *pool, uint32_t max_errors)
{
        assert(pat != NULL);
        assert(pool != NULL);

        Fast_Str_Pool *out = fstr_pool_create();
        size_t n           = pool->len;
        if (n == 0) return out;

        uint32_t min_lcs      = max_errors >= pat->m ? 0 : pat->m - max_errors;
        uint64_t pat_mask     = pat->char_mask;
        const uint64_t *masks = pool->masks;
        const uint32_t *sizes = pool->sizes;
        const Fast_Str *strs  = pool->strs;

        if (min_lcs == 0) {
                fstr_pool_reserve_(out, n);
                for (size_t i = 0; i < n; i++) {
                        fstr_pool_add_with_mask_(out, strs[i], sizes[i], masks[i]);
                }
                return out;
        }

        // Stream masks[] linearly (8 per 64B cache line); touch sizes[]/strs[] only on survivors.
        if (!pat->has_dups) {
                for (size_t i = 0; i < n; i++) {
                        uint64_t missing = pat_mask & ~masks[i];
                        if (fstr_popcount64_(missing) <= max_errors) {
                                if (sizes[i] >= min_lcs && fstr_lcs_(pat, strs[i], sizes[i]) >= min_lcs) {
                                        fstr_pool_add_with_mask_(out, strs[i], sizes[i], masks[i]);
                                }
                        }
                }
        } else {
                const uint32_t *weights = pat->bit_weight;
                for (size_t i = 0; i < n; i++) {
                        uint64_t missing = pat_mask & ~masks[i];
                        uint32_t err     = 0;
                        while (missing != 0) {
                                err += weights[fstr_ctz64_(missing)];
                                if (err > max_errors) break;
                                missing &= missing - 1;
                        }
                        if (err <= max_errors) {
                                if (sizes[i] >= min_lcs && fstr_lcs_(pat, strs[i], sizes[i]) >= min_lcs) {
                                        fstr_pool_add_with_mask_(out, strs[i], sizes[i], masks[i]);
                                }
                        }
                }
        }

        return out;
}

typedef struct fstr_scored_entry_ {
        Fast_Str str;
        size_t idx;
        int64_t score;
} fstr_scored_entry_;

static int
fstr_cmp_scored_entry_(const void *a, const void *b)
{
        const fstr_scored_entry_ *sa = (const fstr_scored_entry_ *) a;
        const fstr_scored_entry_ *sb = (const fstr_scored_entry_ *) b;
        if (sa->score != sb->score) {
                return (sa->score < sb->score) - (sa->score > sb->score);
        }
        return fstr_cmp(sa->str, sb->str);
}

void
fstr_pool_sort_fuzzy(const Fast_Str_Pattern *pat, Fast_Str_Pool *pool)
{
        assert(pat != NULL);
        assert(pool != NULL);

        size_t n = pool->len;
        if (n <= 1) return;

        fstr_scored_entry_ *entries = (fstr_scored_entry_ *) fstr_xmalloc_array_(n, sizeof(*entries));
        size_t *order               = (size_t *) fstr_xmalloc_array_(n, sizeof(*order));

        for (size_t i = 0; i < n; i++) {
                entries[i].str   = pool->strs[i];
                entries[i].idx   = i;
                entries[i].score = fstr_score_(pat, pool->strs[i], pool->sizes[i]);
        }

        qsort(entries, n, sizeof(*entries), fstr_cmp_scored_entry_);

        for (size_t i = 0; i < n; i++)
                order[i] = entries[i].idx;
        fstr_pool_reorder_(pool, order);

        free(order);
        free(entries);
}

#endif /* INCLUDE_FSTR_IMPLEMENTATION */

#ifdef __cplusplus
}
#endif

#endif /* FSTR_H_ */

/*
-----------------------------------------------------------------------------
zlib License
Copyright (c) 2026 Hugo Coto Florez. All rights reserved.

This software is provided 'as-is', without any express or implied
warranty. In no event will the authors be held liable for any damages
arising from the use of this software.

Permission is granted to anyone to use this software for any purpose,
including commercial applications, and to alter it and redistribute it
freely, subject to the following restrictions:

1. The origin of this software must not be misrepresented; you must not
   claim that you wrote the original software. If you use this software
   in a product, an acknowledgment in the product documentation would be
   appreciated but is not required.
2. Altered source versions must be plainly marked as such, and must not be
   misrepresented as being the original software.
3. This notice may not be removed or altered from any source distribution.
-----------------------------------------------------------------------------
*/
