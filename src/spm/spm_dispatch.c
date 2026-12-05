#include "operator.h"
#include "spm.h"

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
