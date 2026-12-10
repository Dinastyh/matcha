#include "spm.h"

#if defined(__aarch64__) || defined(_M_ARM64)

#    include <arm_neon.h>

#    include "operator.h"
#    include "spm_match.h"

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

static inline uint8x16_t spm_neon_load_fold128(const matcha_u8 *p)
{
    return vandq_u8(vld1q_u8(p), vdupq_n_u8(MATCHA_SPM_CASE_FOLD_MASK));
}

MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_neon_filtered_candidates(const matcha_spm_db_t *db,
                             const matcha_u8 *data,
                             size_t off,
                             matcha_u32 mask,
                             matcha_event_handler_t on_event,
                             void *context)
{
    return spm_emit_filtered_candidates(db, data, off, mask, on_event, context);
}

MATCHA_COLD
MATCHA_NOINLINE
static matcha_error_t
spm_neon_filtered_candidates_ci(const matcha_spm_db_t *db,
                                const matcha_u8 *data,
                                size_t off,
                                matcha_u32 mask,
                                matcha_event_handler_t on_event,
                                void *context)
{
    return spm_emit_filtered_candidates_ci(
        db, data, off, mask, on_event, context);
}

static matcha_error_t spm_neon_scan_1len(const matcha_spm_db_t *db,
                                         size_t data_len,
                                         const matcha_u8 *data,
                                         matcha_event_handler_t on_event,
                                         void *context)
{
    const uint8x16_t first = vdupq_n_u8(db->needle[0]);

    size_t off = 0;
    for (; off + 32 <= data_len; off += 32)
    {
        const matcha_u32 m1 =
            spm_neon_movemask(vceqq_u8(first, vld1q_u8(data + off)));
        const matcha_u32 m2 =
            spm_neon_movemask(vceqq_u8(first, vld1q_u8(data + off + 16)));
        const matcha_u32 mask = m1 | (m2 << 16u);
        if (MATCHA_LIKELY(mask == 0))
            continue;
        const matcha_error_t err =
            spm_emit_matches(db, off, mask, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
    }
    if (off + 16 <= data_len)
    {
        const matcha_u32 mask =
            spm_neon_movemask(vceqq_u8(first, vld1q_u8(data + off)));
        const matcha_error_t err =
            spm_emit_matches(db, off, mask, on_event, context);
        if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
            return err;
        off += 16;
    }

    return spm_scan_scalar(db, data, off, data_len - 1, on_event, context);
}

MATCHA_NOINLINE
static matcha_error_t spm_neon_scan_ci(const matcha_spm_db_t *db,
                                       size_t data_len,
                                       const matcha_u8 *data,
                                       matcha_event_handler_t on_event,
                                       void *context)
{
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const uint8x16_t filter0 = vdupq_n_u8(db->needle[f0]);
    const uint8x16_t filter1 = vdupq_n_u8(db->needle[f1]);

    const size_t last_start = data_len - db->needle_len;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const matcha_u32 mask = spm_neon_movemask(vandq_u8(
            vceqq_u8(filter0, spm_neon_load_fold128(data + off + f0)),
            vceqq_u8(filter1, spm_neon_load_fold128(data + off + f1))));
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_neon_filtered_candidates_ci(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar_ci(db, data, off, last_start, on_event, context);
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

    if (spm_is_ci(db))
        return spm_neon_scan_ci(db, data_len, data, on_event, context);

    if (db->needle_len == 1)
        return spm_neon_scan_1len(db, data_len, data, on_event, context);

    const matcha_u8 *needle = db->needle;
    const size_t needle_len = db->needle_len;
    const size_t f0 = db->filter_off0;
    const size_t f1 = db->filter_off1;
    const uint8x16_t filter0 = vdupq_n_u8(needle[f0]);
    const uint8x16_t filter1 = vdupq_n_u8(needle[f1]);

    const size_t last_start = data_len - needle_len;
    size_t off = 0;
    for (; off + 15 <= last_start; off += 16)
    {
        const matcha_u32 mask = spm_neon_movemask(
            vandq_u8(vceqq_u8(filter0, vld1q_u8(data + off + f0)),
                     vceqq_u8(filter1, vld1q_u8(data + off + f1))));
        if (MATCHA_UNLIKELY(mask != 0))
        {
            const matcha_error_t err = spm_neon_filtered_candidates(
                db, data, off, mask, on_event, context);
            if (MATCHA_UNLIKELY(err != MATCHA_SUCCESS))
                return err;
        }
    }

    return spm_scan_scalar(db, data, off, last_start, on_event, context);
}

#endif // defined(__aarch64__) || defined(_M_ARM64)
