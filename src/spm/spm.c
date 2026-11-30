#include "spm.h"

#include <immintrin.h>
#include <string.h>

#include "allocator.h"
#include "operator.h"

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

matcha_error_t matcha_scan(const matcha_spm_db_t *db,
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

    // Scalar tail
    for (; MATCHA_LIKELY(off <= last_start); off++)
    {
        if (MATCHA_UNLIKELY(data[off] != needle[0]))
            continue;
        if (MATCHA_UNLIKELY(data[off + needle_len - 1]
                            != needle[needle_len - 1]))
            continue;
        if (!spm_middle_matches(db, data, off))
            continue;
        err = spm_emit(db, off, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }

    return MATCHA_SUCCESS;
}
