#ifndef MATCHA_SPM_H
#define MATCHA_SPM_H

#include <stddef.h>
#include <stdint.h>

#include "Matcha/err.h"
#include "Matcha/export.h"

#ifdef __cplusplus
extern "C"
{
#endif

    typedef enum
    {
        MATCHA_SPM_NO_FLAGS = 0,
        MATCHA_SPM_CASE_INSENSITIVE = 1
    } matcha_spm_flags_t;

    /* Opaque pattern-matching database handle: the layout is private to the
     * library. Create with matcha_spm_db_create(), release with
     * matcha_spm_db_destroy(). */
    typedef struct matcha_spm_db matcha_spm_db_t;

    typedef int (*matcha_event_handler_t)(uint32_t id,
                                          size_t from,
                                          size_t to,
                                          matcha_spm_flags_t flags,
                                          void *context);

    MATCHA_API matcha_spm_db_t *matcha_spm_db_create(void);

    MATCHA_API void matcha_spm_db_destroy(matcha_spm_db_t *db);

    MATCHA_API matcha_error_t matcha_compile(matcha_spm_db_t *db,
                                             size_t needle_len,
                                             const uint8_t *needle,
                                             uint32_t id,
                                             matcha_spm_flags_t flags);

    MATCHA_API matcha_error_t matcha_scan(const matcha_spm_db_t *db,
                                          size_t data_len,
                                          const uint8_t *data,
                                          matcha_event_handler_t on_event,
                                          void *context);

#ifdef __cplusplus
}
#endif

#endif // !MATCHA_SPM_H
