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
    size_t filter_off0;
    size_t filter_off1;
    matcha_spm_flags_t flags;
    matcha_u32 id;
};

matcha_error_t spm_scan_scalar(const matcha_spm_db_t *db,
                               const matcha_u8 *data,
                               size_t off,
                               size_t last_start,
                               matcha_event_handler_t on_event,
                               void *context);

matcha_error_t spm_scan_scalar_ci(const matcha_spm_db_t *db,
                                  const matcha_u8 *data,
                                  size_t off,
                                  size_t last_start,
                                  matcha_event_handler_t on_event,
                                  void *context);

matcha_error_t spm_scan_base(const matcha_spm_db_t *db,
                             size_t data_len,
                             const matcha_u8 *data,
                             matcha_event_handler_t on_event,
                             void *context);

#if defined(__i386__) || defined(__x86_64__)
matcha_error_t matcha_scan_sse2(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context);

matcha_error_t matcha_scan_avx2(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context);

matcha_error_t matcha_scan_avx512f(const matcha_spm_db_t *db,
                                   size_t data_len,
                                   const matcha_u8 *data,
                                   matcha_event_handler_t on_event,
                                   void *context);
#elif defined(__aarch64__) || defined(_M_ARM64)
matcha_error_t matcha_scan_neon(const matcha_spm_db_t *db,
                                size_t data_len,
                                const matcha_u8 *data,
                                matcha_event_handler_t on_event,
                                void *context);
#endif

#endif // !MATCHA_SPM_INTERNAL_H
