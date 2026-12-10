#ifndef MATCHA_SPM_MATCH_H
#define MATCHA_SPM_MATCH_H

/* Hot-path helpers shared by every scan implementation; static inline so
 * each ISA kernel inlines them. */

#include <string.h>

#include "operator.h"
#include "spm.h"

#define MATCHA_SPM_CASE_FOLD_MASK 0xDFu

static inline bool spm_is_ci(const matcha_spm_db_t *db)
{
    return (db->flags & MATCHA_SPM_CASE_INSENSITIVE) != 0;
}

/* db->needle is pre-folded at compile time in CI mode; buffer bytes are
 * folded on the fly with the same mask, so equality here means "the two
 * bytes differ at most in bit 5". */
static inline bool
spm_ci_equal(const matcha_u8 *data, const matcha_u8 *needle, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        if ((data[i] & MATCHA_SPM_CASE_FOLD_MASK) != needle[i])
            return false;
    }
    return true;
}

static inline bool spm_full_matches(const matcha_spm_db_t *db,
                                    const matcha_u8 *data)
{
    return memcmp(data, db->needle, db->needle_len) == 0;
}

static inline bool spm_full_matches_ci(const matcha_spm_db_t *db,
                                       const matcha_u8 *data)
{
    return spm_ci_equal(data, db->needle, db->needle_len);
}

static inline bool
spm_middle_matches(const matcha_spm_db_t *db, const matcha_u8 *data, size_t pos)
{
    if (db->needle_len < 2)
        return true;
    return memcmp(data + pos + 1, db->needle + 1, db->needle_len - 2) == 0;
}

static inline bool spm_middle_matches_ci(const matcha_spm_db_t *db,
                                         const matcha_u8 *data,
                                         size_t pos)
{
    if (db->needle_len < 2)
        return true;
    return spm_ci_equal(data + pos + 1, db->needle + 1, db->needle_len - 2);
}

static inline matcha_error_t spm_emit(const matcha_spm_db_t *db,
                                      size_t pos,
                                      matcha_event_handler_t on_event,
                                      void *context)
{
    if (MATCHA_UNLIKELY(
            on_event(db->id, pos, pos + db->needle_len, db->flags, context)))
        return MATCHA_CANT_MATCH_DENIED;
    return MATCHA_SUCCESS;
}

static inline matcha_error_t spm_emit_matches(const matcha_spm_db_t *db,
                                              size_t off,
                                              matcha_u32 mask,
                                              matcha_event_handler_t on_event,
                                              void *context)
{
    while (mask != 0)
    {
        const matcha_error_t err =
            spm_emit(db, off + MATCHA_CTZ(mask), on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        mask = MATCHA_CLEAR_LEFT_MOST(mask);
    }
    return MATCHA_SUCCESS;
}

static inline matcha_error_t
spm_emit_filtered_candidates(const matcha_spm_db_t *db,
                             const matcha_u8 *data,
                             size_t off,
                             matcha_u32 mask,
                             matcha_event_handler_t on_event,
                             void *context)
{
    while (mask != 0)
    {
        const size_t pos = off + MATCHA_CTZ(mask);
        if (spm_full_matches(db, data + pos))
        {
            const matcha_error_t err = spm_emit(db, pos, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
        mask = MATCHA_CLEAR_LEFT_MOST(mask);
    }
    return MATCHA_SUCCESS;
}

static inline matcha_error_t
spm_emit_filtered_candidates_ci(const matcha_spm_db_t *db,
                                const matcha_u8 *data,
                                size_t off,
                                matcha_u32 mask,
                                matcha_event_handler_t on_event,
                                void *context)
{
    while (mask != 0)
    {
        const size_t pos = off + MATCHA_CTZ(mask);
        if (spm_full_matches_ci(db, data + pos))
        {
            const matcha_error_t err = spm_emit(db, pos, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
        mask = MATCHA_CLEAR_LEFT_MOST(mask);
    }
    return MATCHA_SUCCESS;
}

#endif // !MATCHA_SPM_MATCH_H
