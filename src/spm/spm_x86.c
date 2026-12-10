#include <string.h>

#include "spm.h"

#if defined(__i386__) || defined(__x86_64__)

#    include <immintrin.h>

#    include "operator.h"
#    include "spm_match.h"

#    define MATCHA_SPM_SATURATED_CANDIDATES 16

MATCHA_TARGET("sse2")
static inline __m128i spm_sse2_load_fold128(const matcha_u8 *p)
{
    return _mm_and_si128(_mm_loadu_si128((const __m128i *)p),
                         _mm_set1_epi8((char)MATCHA_SPM_CASE_FOLD_MASK));
}

MATCHA_TARGET("sse2")
static inline matcha_u32 spm_sse2_filter_mask(const __m128i filter0,
                                              const __m128i filter1,
                                              const matcha_u8 *window,
                                              size_t off0,
                                              size_t off1)
{
    const __m128i read0 = _mm_loadu_si128((const __m128i *)(window + off0));
    const __m128i read1 = _mm_loadu_si128((const __m128i *)(window + off1));
    return (matcha_u32)_mm_movemask_epi8(_mm_and_si128(
        _mm_cmpeq_epi8(filter0, read0), _mm_cmpeq_epi8(filter1, read1)));
}

MATCHA_TARGET("sse2")
static inline matcha_u32 spm_sse2_filter_mask_ci(const __m128i filter0,
                                                 const __m128i filter1,
                                                 const matcha_u8 *window,
                                                 size_t off0,
                                                 size_t off1)
{
    const __m128i read0 = spm_sse2_load_fold128(window + off0);
    const __m128i read1 = spm_sse2_load_fold128(window + off1);
    return (matcha_u32)_mm_movemask_epi8(_mm_and_si128(
        _mm_cmpeq_epi8(filter0, read0), _mm_cmpeq_epi8(filter1, read1)));
}

MATCHA_TARGET("sse2")
static inline bool spm_sse2_verify16(const matcha_u8 *pos,
                                     const __m128i needle_vec,
                                     matcha_u32 lane_mask)
{
    const __m128i eq =
        _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)pos), needle_vec);
    return ((matcha_u32)_mm_movemask_epi8(eq) & lane_mask) == lane_mask;
}

MATCHA_TARGET("sse2")
static inline matcha_u32 spm_sse2_middle_mask(const matcha_spm_db_t *db,
                                              const matcha_u8 *data,
                                              size_t off,
                                              matcha_u32 candidates)
{
    const matcha_u8 *needle = db->needle;
    __m128i mid = _mm_set1_epi8((char)-1);
    for (size_t i = 0; i < db->needle_len; i++)
        mid = _mm_and_si128(
            mid,
            _mm_cmpeq_epi8(_mm_loadu_si128((const __m128i *)(data + off + i)),
                           _mm_set1_epi8((char)needle[i])));
    return candidates & (matcha_u32)_mm_movemask_epi8(mid);
}

MATCHA_TARGET("sse2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_sse2_scan_1len(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const __m128i first = _mm_set1_epi8((char)db->needle[0]);

    size_t off = 0;
    for (; off + 64 <= data_len; off += 64)
    {
        const __m128i read_first =
            _mm_loadu_si128((const __m128i *)(data + off));
        const __m128i read_second =
            _mm_loadu_si128((const __m128i *)(data + off + 16));
        const __m128i read_third =
            _mm_loadu_si128((const __m128i *)(data + off + 32));
        const __m128i read_fourth =
            _mm_loadu_si128((const __m128i *)(data + off + 48));
        const matcha_u32 m1 =
            _mm_movemask_epi8(_mm_cmpeq_epi8(first, read_first));
        const matcha_u32 m2 =
            _mm_movemask_epi8(_mm_cmpeq_epi8(first, read_second));
        const matcha_u32 m3 =
            _mm_movemask_epi8(_mm_cmpeq_epi8(first, read_third));
        const matcha_u32 m4 =
            _mm_movemask_epi8(_mm_cmpeq_epi8(first, read_fourth));
        if (MATCHA_LIKELY((m1 | m2 | m3 | m4) == 0))
            continue;
        matcha_error_t err = spm_emit_matches(db, off, m1, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        err = spm_emit_matches(db, off + 16, m2, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        err = spm_emit_matches(db, off + 32, m3, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        err = spm_emit_matches(db, off + 48, m4, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    for (; off + 16 <= data_len; off += 16)
    {
        const __m128i read_first =
            _mm_loadu_si128((const __m128i *)(data + off));
        const matcha_u32 mask =
            _mm_movemask_epi8(_mm_cmpeq_epi8(first, read_first));
        const matcha_error_t err =
            spm_emit_matches(db, off, mask, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }

    return spm_scan_scalar(db, data, off, data_len - 1, on_event, context);
}

MATCHA_TARGET("sse2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_sse2_scan_short(const matcha_spm_db_t *db,
                                          size_t data_len,
                                          const matcha_u8 *data,
                                          matcha_event_handler_t on_event,
                                          void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m128i filter0 = _mm_set1_epi8((char)needle[f0]);
    const __m128i filter1 = _mm_set1_epi8((char)needle[f1]);

    matcha_u8 pad[16] = { 0 };
    (void)memcpy(pad, needle, needle_len);
    const __m128i needle_vec = _mm_loadu_si128((const __m128i *)pad);
    const matcha_u32 lane_mask =
        needle_len < 16 ? ((matcha_u32)1 << needle_len) - 1u : 0xFFFFu;

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const matcha_u32 mask =
            spm_sse2_filter_mask(filter0, filter1, data + off, f0, f1);
        if (MATCHA_LIKELY(mask == 0))
            continue;

        if (mask != 0xFFFFu)
        {
            matcha_u32 candidates = mask;
            while (candidates != 0)
            {
                const size_t pos = off + MATCHA_CTZ(candidates);
                const bool verified = pos + 16 <= data_len
                    ? spm_sse2_verify16(data + pos, needle_vec, lane_mask)
                    : memcmp(data + pos, needle, needle_len) == 0;
                if (verified)
                {
                    const matcha_error_t err =
                        spm_emit(db, pos, on_event, context);
                    if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                        return err;
                }
                candidates = MATCHA_CLEAR_LEFT_MOST(candidates);
            }
        }
        else
        {
            const matcha_u32 survivors =
                spm_sse2_middle_mask(db, data, off, mask);
            const matcha_error_t err =
                spm_emit_matches(db, off, survivors, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("sse2")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_sse2_filtered_candidates(const matcha_spm_db_t *db,
                             const matcha_u8 *data,
                             size_t off,
                             matcha_u32 mask,
                             matcha_event_handler_t on_event,
                             void *context)
{
    return spm_emit_filtered_candidates(db, data, off, mask, on_event, context);
}

MATCHA_TARGET("sse2")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_sse2_filtered_candidates_ci(const matcha_spm_db_t *db,
                                const matcha_u8 *data,
                                size_t off,
                                matcha_u32 mask,
                                matcha_event_handler_t on_event,
                                void *context)
{
    return spm_emit_filtered_candidates_ci(
        db, data, off, mask, on_event, context);
}

MATCHA_TARGET("sse2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_sse2_scan_long(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m128i filter0 = _mm_set1_epi8((char)needle[f0]);
    const __m128i filter1 = _mm_set1_epi8((char)needle[f1]);

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const matcha_u32 mask =
            spm_sse2_filter_mask(filter0, filter1, data + off, f0, f1);
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_sse2_filtered_candidates(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("sse2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_sse2_scan_ci(const matcha_spm_db_t *db,
                                       size_t data_len,
                                       const matcha_u8 *data,
                                       matcha_event_handler_t on_event,
                                       void *context)
{
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m128i filter0 = _mm_set1_epi8((char)db->needle[f0]);
    const __m128i filter1 = _mm_set1_epi8((char)db->needle[f1]);

    const size_t last_start = data_len - db->needle_len;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const matcha_u32 mask =
            spm_sse2_filter_mask_ci(filter0, filter1, data + off, f0, f1);
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_sse2_filtered_candidates_ci(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar_ci(db, data, off, last_start, on_event, context);
}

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

    if (spm_is_ci(db))
        return spm_sse2_scan_ci(db, data_len, data, on_event, context);

    if (db->needle_len == 1)
        return spm_sse2_scan_1len(db, data_len, data, on_event, context);

    if (db->needle_len > 16)
        return spm_sse2_scan_long(db, data_len, data, on_event, context);
    return spm_sse2_scan_short(db, data_len, data, on_event, context);
}

MATCHA_TARGET("avx2")
static inline __m256i spm_avx2_load_fold256(const matcha_u8 *p)
{
    return _mm256_and_si256(_mm256_loadu_si256((const __m256i *)p),
                            _mm256_set1_epi8((char)MATCHA_SPM_CASE_FOLD_MASK));
}

MATCHA_TARGET("avx2")
static inline matcha_u32 spm_avx2_filter_mask(const __m256i filter0,
                                              const __m256i filter1,
                                              const matcha_u8 *window,
                                              size_t off0,
                                              size_t off1)
{
    const __m256i read0 = _mm256_loadu_si256((const __m256i *)(window + off0));
    const __m256i read1 = _mm256_loadu_si256((const __m256i *)(window + off1));
    return (matcha_u32)_mm256_movemask_epi8(_mm256_and_si256(
        _mm256_cmpeq_epi8(filter0, read0), _mm256_cmpeq_epi8(filter1, read1)));
}

MATCHA_TARGET("avx2")
static inline matcha_u32 spm_avx2_filter_mask_ci(const __m256i filter0,
                                                 const __m256i filter1,
                                                 const matcha_u8 *window,
                                                 size_t off0,
                                                 size_t off1)
{
    const __m256i read0 = spm_avx2_load_fold256(window + off0);
    const __m256i read1 = spm_avx2_load_fold256(window + off1);
    return (matcha_u32)_mm256_movemask_epi8(_mm256_and_si256(
        _mm256_cmpeq_epi8(filter0, read0), _mm256_cmpeq_epi8(filter1, read1)));
}

MATCHA_TARGET("avx2")
static inline bool spm_avx2_verify32(const matcha_u8 *pos,
                                     const __m256i needle_vec,
                                     matcha_u32 lane_mask)
{
    const __m256i eq =
        _mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i *)pos), needle_vec);
    return ((matcha_u32)_mm256_movemask_epi8(eq) & lane_mask) == lane_mask;
}

MATCHA_TARGET("avx2")
static inline matcha_u32 spm_avx2_middle_mask(const matcha_spm_db_t *db,
                                              const matcha_u8 *data,
                                              size_t off,
                                              matcha_u32 candidates)
{
    const matcha_u8 *needle = db->needle;
    __m256i mid = _mm256_set1_epi8((char)-1);
    for (size_t i = 0; i < db->needle_len; i++)
        mid = _mm256_and_si256(
            mid,
            _mm256_cmpeq_epi8(
                _mm256_loadu_si256((const __m256i *)(data + off + i)),
                _mm256_set1_epi8((char)needle[i])));
    return candidates & (matcha_u32)_mm256_movemask_epi8(mid);
}

MATCHA_TARGET("avx2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_avx2_scan_1len(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const __m256i first = _mm256_set1_epi8((char)db->needle[0]);

    size_t off = 0;
    for (; off + 64 <= data_len; off += 64)
    {
        const __m256i read_first =
            _mm256_loadu_si256((const __m256i *)(data + off));
        const __m256i read_second =
            _mm256_loadu_si256((const __m256i *)(data + off + 32));
        const matcha_u32 m1 =
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(first, read_first));
        const matcha_u32 m2 =
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(first, read_second));
        if (MATCHA_LIKELY((m1 | m2) == 0))
            continue;
        matcha_error_t err = spm_emit_matches(db, off, m1, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        err = spm_emit_matches(db, off + 32, m2, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    if (off + 32 <= data_len)
    {
        const __m256i read_first =
            _mm256_loadu_si256((const __m256i *)(data + off));
        const matcha_u32 mask =
            _mm256_movemask_epi8(_mm256_cmpeq_epi8(first, read_first));
        const matcha_error_t err =
            spm_emit_matches(db, off, mask, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        off += 32;
    }

    return spm_scan_scalar(db, data, off, data_len - 1, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_avx2_saturated_candidates(const matcha_spm_db_t *db,
                              const matcha_u8 *data,
                              size_t off,
                              matcha_u32 mask,
                              matcha_event_handler_t on_event,
                              void *context)
{
    mask = spm_avx2_middle_mask(db, data, off, mask);
    return spm_emit_matches(db, off, mask, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_avx2_scan_short(const matcha_spm_db_t *db,
                                          size_t data_len,
                                          const matcha_u8 *data,
                                          matcha_event_handler_t on_event,
                                          void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m256i filter0 = _mm256_set1_epi8((char)needle[f0]);
    const __m256i filter1 = _mm256_set1_epi8((char)needle[f1]);

    matcha_u8 pad[32] = { 0 };
    (void)memcpy(pad, needle, needle_len);
    const __m256i needle_vec = _mm256_loadu_si256((const __m256i *)pad);
    const matcha_u32 lane_mask =
        needle_len < 32 ? ((matcha_u32)1 << needle_len) - 1u : 0xFFFFFFFFu;

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 31 <= last_start; off += 32)
    {
        const matcha_u32 mask =
            spm_avx2_filter_mask(filter0, filter1, data + off, f0, f1);

        if (MATCHA_LIKELY(mask == 0))
            continue;

        if (MATCHA_POPCOUNT(mask) < MATCHA_SPM_SATURATED_CANDIDATES)
        {
            matcha_u32 candidates = mask;
            while (candidates != 0)
            {
                const size_t pos = off + MATCHA_CTZ(candidates);
                const bool verified = pos + 32 <= data_len
                    ? spm_avx2_verify32(data + pos, needle_vec, lane_mask)
                    : memcmp(data + pos, needle, needle_len) == 0;
                if (verified)
                {
                    const matcha_error_t err =
                        spm_emit(db, pos, on_event, context);
                    if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                        return err;
                }
                candidates = MATCHA_CLEAR_LEFT_MOST(candidates);
            }
        }
        else
        {
            const matcha_error_t err = spm_avx2_saturated_candidates(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_avx2_filtered_candidates(const matcha_spm_db_t *db,
                             const matcha_u8 *data,
                             size_t off,
                             matcha_u32 mask,
                             matcha_event_handler_t on_event,
                             void *context)
{
    return spm_emit_filtered_candidates(db, data, off, mask, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_avx2_filtered_candidates_ci(const matcha_spm_db_t *db,
                                const matcha_u8 *data,
                                size_t off,
                                matcha_u32 mask,
                                matcha_event_handler_t on_event,
                                void *context)
{
    return spm_emit_filtered_candidates_ci(
        db, data, off, mask, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_avx2_scan_long(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m256i filter0 = _mm256_set1_epi8((char)needle[f0]);
    const __m256i filter1 = _mm256_set1_epi8((char)needle[f1]);

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 31 <= last_start; off += 32)
    {
        const matcha_u32 mask =
            spm_avx2_filter_mask(filter0, filter1, data + off, f0, f1);
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_avx2_filtered_candidates(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

MATCHA_TARGET("avx2")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_avx2_scan_ci(const matcha_spm_db_t *db,
                                       size_t data_len,
                                       const matcha_u8 *data,
                                       matcha_event_handler_t on_event,
                                       void *context)
{
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m256i filter0 = _mm256_set1_epi8((char)db->needle[f0]);
    const __m256i filter1 = _mm256_set1_epi8((char)db->needle[f1]);

    const size_t last_start = data_len - db->needle_len;
    size_t off = 0;
    for (; off + 31 <= last_start; off += 32)
    {
        const matcha_u32 mask =
            spm_avx2_filter_mask_ci(filter0, filter1, data + off, f0, f1);
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_avx2_filtered_candidates_ci(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar_ci(db, data, off, last_start, on_event, context);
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

    if (spm_is_ci(db))
        return spm_avx2_scan_ci(db, data_len, data, on_event, context);

    if (db->needle_len == 1)
        return spm_avx2_scan_1len(db, data_len, data, on_event, context);

    if (db->needle_len > 32)
        return spm_avx2_scan_long(db, data_len, data, on_event, context);
    return spm_avx2_scan_short(db, data_len, data, on_event, context);
}

MATCHA_TARGET("avx512f")
static inline __m512i spm_avx512_load_fold512(const matcha_u8 *p)
{
    return _mm512_and_si512(_mm512_loadu_si512(p),
                            _mm512_set1_epi8((char)MATCHA_SPM_CASE_FOLD_MASK));
}

MATCHA_TARGET("avx512f")
static inline __mmask16 spm_avx512_zero_byte_mask(const __m512i v)
{
    const __m512i v01 = _mm512_set1_epi32(0x01010101);
    const __m512i v80 = _mm512_set1_epi32((int)0x80808080u);

    const __m512i v1 = _mm512_sub_epi32(v, v01);
    const __m512i tmp1 = _mm512_ternarylogic_epi32(v1, v, v80, 0x20);

    return _mm512_test_epi32_mask(tmp1, tmp1);
}

MATCHA_TARGET("avx512f")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t spm_avx512_emit_dword(const matcha_spm_db_t *db,
                                            const matcha_u8 *data,
                                            size_t base,
                                            matcha_event_handler_t on_event,
                                            void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;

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
        const matcha_error_t err = spm_emit(db, pos, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    return MATCHA_SUCCESS;
}

MATCHA_TARGET("avx512f")
MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t spm_avx512_emit_dword_ci(const matcha_spm_db_t *db,
                                               const matcha_u8 *data,
                                               size_t base,
                                               matcha_event_handler_t on_event,
                                               void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;

    for (size_t k = 0; k < 4; k++)
    {
        const size_t pos = base + k;
        if (MATCHA_UNLIKELY((data[pos] & MATCHA_SPM_CASE_FOLD_MASK)
                            != needle[0]))
            continue;
        if (MATCHA_UNLIKELY(
                (data[pos + needle_len - 1] & MATCHA_SPM_CASE_FOLD_MASK)
                != needle[needle_len - 1]))
            continue;
        if (!spm_middle_matches_ci(db, data, pos))
            continue;
        const matcha_error_t err = spm_emit(db, pos, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    return MATCHA_SUCCESS;
}

MATCHA_TARGET("avx512f")
static inline matcha_error_t
spm_avx512_emit_1len(const matcha_spm_db_t *db,
                     const matcha_u8 *data,
                     size_t off,
                     matcha_u32 mask,
                     const matcha_u8 *needle,
                     matcha_event_handler_t on_event,
                     void *context)
{
    while (mask != 0)
    {
        const size_t base = off + 4 * (size_t)MATCHA_CTZ(mask);
        for (size_t k = 0; k < 4; k++)
        {
            if (MATCHA_UNLIKELY(data[base + k] != needle[0]))
                continue;
            const matcha_error_t err =
                spm_emit(db, base + k, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
        mask = MATCHA_CLEAR_LEFT_MOST(mask);
    }
    return MATCHA_SUCCESS;
}

MATCHA_TARGET("avx512f")
static matcha_error_t spm_avx512_scan_1len(const matcha_spm_db_t *db,
                                           size_t data_len,
                                           const matcha_u8 *data,
                                           matcha_event_handler_t on_event,
                                           void *context)
{
    const matcha_u8 *needle = db->needle;
    const __m512i first = _mm512_set1_epi8((char)needle[0]);

    size_t off = 0;
    for (; off + 128 <= data_len; off += 128)
    {
        matcha_u32 mask = spm_avx512_zero_byte_mask(
            _mm512_xor_si512(_mm512_loadu_si512(data + off), first));
        mask |= (matcha_u32)spm_avx512_zero_byte_mask(_mm512_xor_si512(
                    _mm512_loadu_si512(data + off + 64), first))
            << 16u;
        if (MATCHA_LIKELY(mask == 0))
            continue;
        const matcha_error_t err = spm_avx512_emit_1len(
            db, data, off, mask, needle, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    if (off + 64 <= data_len)
    {
        const matcha_u32 mask = spm_avx512_zero_byte_mask(
            _mm512_xor_si512(_mm512_loadu_si512(data + off), first));
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_avx512_emit_1len(
                db, data, off, mask, needle, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
        off += 64;
    }

    return spm_scan_scalar(db, data, off, data_len - 1, on_event, context);
}

MATCHA_TARGET("avx512f")
MATCHA_NOINLINE
MATCHA_ALIGNED(64)
static matcha_error_t spm_avx512_scan_ci(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m512i filter0 = _mm512_set1_epi8((char)needle[f0]);
    const __m512i filter1 = _mm512_set1_epi8((char)needle[f1]);

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 63 <= last_start; off += 64)
    {
        const __m512i read0 = spm_avx512_load_fold512(data + off + f0);
        const __m512i read1 = spm_avx512_load_fold512(data + off + f1);

        const __m512i zeros = _mm512_ternarylogic_epi32(
            _mm512_xor_si512(read0, filter0), read1, filter1, 0xf6);

        matcha_u32 mask = spm_avx512_zero_byte_mask(zeros);
        while (mask != 0)
        {
            const size_t base = off + f0 + 4 * (size_t)MATCHA_CTZ(mask);
            const matcha_error_t err =
                spm_avx512_emit_dword_ci(db, data, base, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar_ci(db, data, off, last_start, on_event, context);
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

    if (spm_is_ci(db))
        return spm_avx512_scan_ci(db, data_len, data, on_event, context);

    if (db->needle_len == 1)
        return spm_avx512_scan_1len(db, data_len, data, on_event, context);

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const __m512i filter0 = _mm512_set1_epi8((char)needle[f0]);
    const __m512i filter1 = _mm512_set1_epi8((char)needle[f1]);

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 63 <= last_start; off += 64)
    {
        const __m512i read0 = _mm512_loadu_si512(data + off + f0);
        const __m512i read1 = _mm512_loadu_si512(data + off + f1);

        const __m512i zeros = _mm512_ternarylogic_epi32(
            _mm512_xor_si512(read0, filter0), read1, filter1, 0xf6);

        matcha_u32 mask = spm_avx512_zero_byte_mask(zeros);
        while (mask != 0)
        {
            const size_t base = off + f0 + 4 * (size_t)MATCHA_CTZ(mask);
            const matcha_error_t err =
                spm_avx512_emit_dword(db, data, base, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
            mask = MATCHA_CLEAR_LEFT_MOST(mask);
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

#endif // defined(__i386__) || defined(__x86_64__)
