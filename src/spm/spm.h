#ifndef MATCHA_SPM_INTERNAL_H
#define MATCHA_SPM_INTERNAL_H

/* Internal definitions. The public API lives in Matcha/spm.h, where
 * matcha_spm_db_t is only forward-declared (opaque to consumers). */

#include "Matcha/spm.h"
#include "type.h"

struct matcha_spm_db
{
    matcha_u8 *needle;
    size_t needle_len;
    matcha_spm_flags_t flags;
    matcha_u32 id;
};

#endif // !MATCHA_SPM_INTERNAL_H
