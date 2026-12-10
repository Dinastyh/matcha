#include "spm.h"

#include <string.h>

#include "allocator.h"
#include "operator.h"
#include "spm_match.h"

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

    if (flags & MATCHA_SPM_CASE_INSENSITIVE)
        for (size_t i = 0; i < pattern_len; i++)
            db->needle[i] = (matcha_u8)(pattern[i] & MATCHA_SPM_CASE_FOLD_MASK);
    else
        (void)memcpy(db->needle, pattern, pattern_len);
    db->needle_len = pattern_len;

    size_t k = 0;
    while (k + 1 < pattern_len && db->needle[k] == db->needle[k + 1])
        k++;
    db->filter_off0 = k + 1 < pattern_len ? k : 0;
    db->filter_off1 = k + 1 < pattern_len ? k + 1 : 0;

    db->id = id;
    db->flags = flags;

    return MATCHA_SUCCESS;
}

matcha_error_t spm_scan_scalar(const matcha_spm_db_t *db,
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

matcha_error_t spm_scan_scalar_ci(const matcha_spm_db_t *db,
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
        if (MATCHA_UNLIKELY((data[off] & MATCHA_SPM_CASE_FOLD_MASK)
                            != needle[0]))
            continue;
        if (MATCHA_UNLIKELY(
                (data[off + needle_len - 1] & MATCHA_SPM_CASE_FOLD_MASK)
                != needle[needle_len - 1]))
            continue;
        if (!spm_middle_matches_ci(db, data, off))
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

    if (spm_is_ci(db))
        return spm_scan_scalar_ci(
            db, data, 0, data_len - db->needle_len, on_event, context);

    return spm_scan_scalar(
        db, data, 0, data_len - db->needle_len, on_event, context);
}
