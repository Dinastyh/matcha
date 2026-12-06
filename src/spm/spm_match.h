#ifndef MATCHA_SPM_MATCH_H
#define MATCHA_SPM_MATCH_H

/* Hot-path helpers shared by every scan implementation; static inline so
 * each ISA kernel inlines them. */

#include <string.h>

#include "operator.h"
#include "spm.h"

static inline bool
spm_middle_matches(const matcha_spm_db_t *db, const matcha_u8 *data, size_t pos)
{
    if (db->needle_len < 2)
        return true;
    return memcmp(data + pos + 1, db->needle + 1, db->needle_len - 2) == 0;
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
        if (memcmp(data + pos, db->needle, db->needle_len) == 0)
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
