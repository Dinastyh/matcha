#include "spm.h"

#include <string.h>

#include "allocator.h"
#include "operator.h"

#if defined(__i386__) || defined(__x86_64__)
#    include <immintrin.h>
#elif defined(__aarch64__) || defined(_M_ARM64)
#    include <arm_neon.h>
#endif

#define MATCHA_ISA_BASE 0
#define MATCHA_ISA_SSE2 1
#define MATCHA_ISA_AVX2 2
#define MATCHA_ISA_AVX512F 3
#define MATCHA_ISA_NEON 4

typedef matcha_error_t (*matcha_scan_fn_t)(const matcha_spm_db_t *db,
                                           size_t data_len,
                                           const matcha_u8 *data,
                                           matcha_event_handler_t on_event,
                                           void *context);

matcha_spm_db_t *matcha_spm_db_create(void)
{
    return matcha_allocator.calloc(1, sizeof(matcha_spm_db_t));
}

void matcha_spm_db_destroy(matcha_spm_db_t *db)
{
#ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db))
        return;
#endif
    matcha_allocator.free((void *)db->needle);
    matcha_allocator.free(db);
}

matcha_error_t matcha_compile(matcha_spm_db_t *db,
                              size_t pattern_len,
                              const matcha_u8 *pattern,
                              matcha_u32 id,
                              matcha_spm_flags_t flags)
{
#ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!pattern) || MATCHA_UNLIKELY(!db)
        || MATCHA_UNLIKELY(pattern_len == 0))
        return MATCHA_INVALID_PARAMETERS;
#endif

    matcha_allocator.free(db->needle);
    (void)memset(db, 0, sizeof(matcha_spm_db_t));
    db->needle = matcha_allocator.malloc(pattern_len);
    if (!db->needle)
        return MATCHA_BAD_ALLOC;

    (void)memcpy(db->needle, pattern, pattern_len);
    db->needle_len = pattern_len;
    db->id = id;
    db->flags = flags;

    return MATCHA_SUCCESS;
}

static inline int
spm_middle_matches(const matcha_spm_db_t *db, const matcha_u8 *data, size_t pos)
{
    if (db->needle_len < 2)
        return 1;
    return memcmp(data + pos + 1, db->needle + 1, db->needle_len - 2) == 0;
}

static matcha_error_t spm_emit(const matcha_spm_db_t *db,
                               size_t pos,
                               matcha_event_handler_t on_event,
                               void *context)
{
    if (MATCHA_UNLIKELY(
            on_event(db->id, pos, pos + db->needle_len, db->flags, context)))
        return MATCHA_CANT_MATCH_DENIED;
    return MATCHA_SUCCESS;
}

static matcha_error_t spm_scan_scalar(const matcha_spm_db_t *db,
                                      const matcha_u8 *data,
                                      size_t off,
                                      size_t last_start,
                                      matcha_event_handler_t on_event,
                                      void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;

    for (; MATCHA_LIKELY(off <= last_start); off++)
    {
        if (MATCHA_UNLIKELY(data[off] != needle[0]))
            continue;
        if (MATCHA_UNLIKELY(data[off + needle_len - 1]
                            != needle[needle_len - 1]))
            continue;
        if (!spm_middle_matches(db, data, off))
            continue;
        if (MATCHA_UNLIKELY(spm_emit(db, off, on_event, context)
                            != MATCHA_SUCCESS))
            return MATCHA_CANT_MATCH_DENIED;
    }

    return MATCHA_SUCCESS;
}

matcha_error_t spm_scan_base(const matcha_spm_db_t *db,
                             size_t data_len,
                             const matcha_u8 *data,
                             matcha_event_handler_t on_event,
                             void *context)
{
#ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    return spm_scan_scalar(
        db, data, 0, data_len - db->needle_len, on_event, context);
}

#if defined(__i386__) || defined(__x86_64__)

MATCHA_TARGET("sse2")
matcha_error_t matcha_scan_sse2(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const __m128i first = _mm_set1_epi8((char)needle[0]);
    const __m128i last = _mm_set1_epi8((char)needle[needle_len - 1]);

    const size_t last_start = data_len - needle_len;
    matcha_error_t err = MATCHA_SUCCESS;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const __m128i read_first =
            _mm_loadu_si128((const __m128i *)(data + off));
        const __m128i read_last =
            _mm_loadu_si128((const __m128i *)(data + off + needle_len - 1));

        matcha_u32 mask =
            _mm_movemask_epi8(_mm_and_si128(_mm_cmpeq_epi8(first, read_first),
                                            _mm_cmpeq_epi8(last, read_last)));

        while (mask != 0)
        {
            const size_t pos = off + MATCHA_CTZ(mask);
            if (spm_middle_matches(db, data, pos))
            {
                err = spm_emit(db, pos, on_event, context);
                if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                    return err;
            }
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("avx2")
matcha_error_t matcha_scan_avx2(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const __m256i first = _mm256_set1_epi8((char)needle[0]);
    const __m256i last = _mm256_set1_epi8((char)needle[needle_len - 1]);

    const size_t last_start = data_len - needle_len;
    matcha_error_t err = MATCHA_SUCCESS;
    size_t off = 0;
    for (; off + 31 <= last_start; off += 32)
    {
        const __m256i read_first =
            _mm256_loadu_si256((const __m256i *)(data + off));
        const __m256i read_last =
            _mm256_loadu_si256((const __m256i *)(data + off + needle_len - 1));

        matcha_u32 mask = _mm256_movemask_epi8(
            _mm256_and_si256(_mm256_cmpeq_epi8(first, read_first),
                             _mm256_cmpeq_epi8(last, read_last)));

        while (mask != 0)
        {
            const size_t pos = off + MATCHA_CTZ(mask);
            if (spm_middle_matches(db, data, pos))
            {
                err = spm_emit(db, pos, on_event, context);
                if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                    return err;
            }
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("avx512f")
static inline __mmask16 spm_zero_byte_mask(const __m512i v)
{
    const __m512i v01 = _mm512_set1_epi32(0x01010101);
    const __m512i v80 = _mm512_set1_epi32((int)0x80808080u);

    const __m512i v1 = _mm512_sub_epi32(v, v01);
    const __m512i tmp1 = _mm512_ternarylogic_epi32(v1, v, v80, 0x20);

    return _mm512_test_epi32_mask(tmp1, tmp1);
}

MATCHA_TARGET("avx512f")
matcha_error_t matcha_scan_avx512f(const matcha_spm_db_t *db,
                                   size_t data_len,
                                   const matcha_u8 *data,
                                   matcha_event_handler_t on_event,
                                   void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const __m512i first = _mm512_set1_epi8((char)needle[0]);
    const __m512i last = _mm512_set1_epi8((char)needle[needle_len - 1]);

    const size_t last_start = data_len - needle_len;
    matcha_error_t err = MATCHA_SUCCESS;
    size_t off = 0;
    for (; off + 63 <= last_start; off += 64)
    {
        const __m512i read_first = _mm512_loadu_si512(data + off);
        const __m512i read_last =
            _mm512_loadu_si512(data + off + needle_len - 1);

        const __m512i first_zeros = _mm512_xor_si512(read_first, first);
        const __m512i zeros =
            _mm512_ternarylogic_epi32(first_zeros, read_last, last, 0xf6);

        matcha_u32 mask = spm_zero_byte_mask(zeros);
        while (mask != 0)
        {
            const size_t base = off + 4 * (size_t)MATCHA_CTZ(mask);
            for (size_t k = 0; k < 4; k++)
            {
                const size_t pos = base + k;
                if (MATCHA_UNLIKELY(data[pos] != needle[0]))
                    continue;
                if (MATCHA_UNLIKELY(data[pos + needle_len - 1]
                                    != needle[needle_len - 1]))
                    continue;
                if (!spm_middle_matches(db, data, pos))
                    continue;
                err = spm_emit(db, pos, on_event, context);
                if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                    return err;
            }
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

#elif defined(__aarch64__) || defined(_M_ARM64)

static inline matcha_u32 spm_neon_movemask(const uint8x16_t v)
{
    static constexpr matcha_u8 weights[16] = { 1, 2, 4, 8, 16, 32, 64, 128,
                                               1, 2, 4, 8, 16, 32, 64, 128 };
    const uint8x16_t w = vld1q_u8(weights);
    const uint8x16_t b = vshrq_n_u8(v, 7);
    const matcha_u32 lo =
        (matcha_u32)vaddvq_u16(vmull_u8(vget_low_u8(b), vget_low_u8(w)));
    const matcha_u32 hi =
        (matcha_u32)vaddvq_u16(vmull_u8(vget_high_u8(b), vget_high_u8(w)));
    return lo | (hi << 8);
}

matcha_error_t matcha_scan_neon(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const uint8x16_t first = vdupq_n_u8(needle[0]);
    const uint8x16_t last = vdupq_n_u8(needle[needle_len - 1]);

    const size_t last_start = data_len - needle_len;
    matcha_error_t err = MATCHA_SUCCESS;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const uint8x16_t read_first = vld1q_u8(data + off);
        const uint8x16_t read_last = vld1q_u8(data + off + needle_len - 1);

        matcha_u32 mask = spm_neon_movemask(
            vandq_u8(vceqq_u8(first, read_first), vceqq_u8(last, read_last)));

        while (mask != 0)
        {
            const size_t pos = off + MATCHA_CTZ(mask);
            if (spm_middle_matches(db, data, pos))
            {
                err = spm_emit(db, pos, on_event, context);
                if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                    return err;
            }
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

#endif

#if defined(MATCHA_DISPATCH_IFUNC)

static matcha_scan_fn_t spm_scan_resolver(void)
{
#    if defined(__i386__) || defined(__x86_64__)
    __builtin_cpu_init();
    if (__builtin_cpu_supports("avx512f"))
        return matcha_scan_avx512f;
    if (__builtin_cpu_supports("avx2"))
        return matcha_scan_avx2;
    if (__builtin_cpu_supports("sse2"))
        return matcha_scan_sse2;
#    elif defined(__aarch64__) || defined(_M_ARM64)
    return matcha_scan_neon;
#    endif
    return spm_scan_base;
}

MATCHA_API matcha_error_t matcha_scan(const matcha_spm_db_t *db,
                                      size_t data_len,
                                      const matcha_u8 *data,
                                      matcha_event_handler_t on_event,
                                      void *context)
    __attribute__((ifunc("spm_scan_resolver")));

#elif defined(MATCHA_DISPATCH_STATIC)

matcha_error_t matcha_scan(const matcha_spm_db_t *db,
                           size_t data_len,
                           const matcha_u8 *data,
                           matcha_event_handler_t on_event,
                           void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

#    if defined(__i386__) || defined(__x86_64__)
#        if MATCHA_DISPATCH_ISA == MATCHA_ISA_AVX512F
    return matcha_scan_avx512f(db, data_len, data, on_event, context);
#        elif MATCHA_DISPATCH_ISA == MATCHA_ISA_AVX2
    return matcha_scan_avx2(db, data_len, data, on_event, context);
#        elif MATCHA_DISPATCH_ISA == MATCHA_ISA_SSE2
    return matcha_scan_sse2(db, data_len, data, on_event, context);
#        else
    return spm_scan_base(db, data_len, data, on_event, context);
#        endif
#    elif defined(__aarch64__) || defined(_M_ARM64)
#        if MATCHA_DISPATCH_ISA == MATCHA_ISA_NEON
    return matcha_scan_neon(db, data_len, data, on_event, context);
#        else
    return spm_scan_base(db, data_len, data, on_event, context);
#        endif
#    else
    return spm_scan_base(db, data_len, data, on_event, context);
#    endif
}

#else

static const matcha_scan_fn_t spm_scan_table[] = {
    [MATCHA_ISA_BASE] = spm_scan_base,
#    if defined(__i386__) || defined(__x86_64__)
    [MATCHA_ISA_SSE2] = matcha_scan_sse2,
    [MATCHA_ISA_AVX2] = matcha_scan_avx2,
    [MATCHA_ISA_AVX512F] = matcha_scan_avx512f,
#    elif defined(__aarch64__) || defined(_M_ARM64)
    [MATCHA_ISA_NEON] = matcha_scan_neon,
#    endif
};

static size_t spm_scan_active = MATCHA_ISA_BASE;

matcha_error_t matcha_scan(const matcha_spm_db_t *db,
                           size_t data_len,
                           const matcha_u8 *data,
                           matcha_event_handler_t on_event,
                           void *context)
{
#    ifndef MATCHA_NO_PARAM_CHECKS
    if (MATCHA_UNLIKELY(!db) || MATCHA_UNLIKELY(!db->needle)
        || MATCHA_UNLIKELY(!data) || MATCHA_UNLIKELY(!on_event))
        return MATCHA_INVALID_PARAMETERS;
#    endif

    if (MATCHA_UNLIKELY(data_len < db->needle_len))
        return MATCHA_SUCCESS;

    return spm_scan_table[spm_scan_active](
        db, data_len, data, on_event, context);
}

#endif

MATCHA_API matcha_error_t matcha_init(void)
{
#if defined(MATCHA_DISPATCH_RUNTIME)
#    if defined(__i386__) || defined(__x86_64__)
    if (__builtin_cpu_supports("avx512f"))
        spm_scan_active = MATCHA_ISA_AVX512F;
    else if (__builtin_cpu_supports("avx2"))
        spm_scan_active = MATCHA_ISA_AVX2;
    else if (__builtin_cpu_supports("sse2"))
        spm_scan_active = MATCHA_ISA_SSE2;
#    elif defined(__aarch64__) || defined(_M_ARM64)
    spm_scan_active = MATCHA_ISA_NEON;
#    endif
#endif
    return MATCHA_SUCCESS;
}
