#ifndef MATCHA_UTILS_OPERATOR_H
#define MATCHA_UTILS_OPERATOR_H

/* Every helper is MATCHA_-prefixed: these headers can end up included in
 * third-party translation units (tests, vendored/subproject builds), and
 * generic macro names (LIKELY, FFS, ...) are a classic source of
 * preprocessor collisions with consumer code. */

#define MATCHA_LIKELY(E) __builtin_expect(!!(E), 1)
#define MATCHA_UNLIKELY(E) __builtin_expect(!!(E), 0)

#if defined(__GNUC__) || defined(__clang__)
#    define MATCHA_TARGET(isa) __attribute__((target(isa)))
#else
#    define MATCHA_TARGET(isa)
#endif

#define MATCHA_FFS(M) __builtin_ffs(M)
#define MATCHA_CTZ(M) __builtin_ctz(M)
#define MATCHA_POPCOUNT(M) __builtin_popcount(M)
#define MATCHA_CLEAR_LEFT_MOST(M) ((M) & ((M) - 1))
#if defined(__GNUC__) || defined(__clang__)
#    define MATCHA_PREFETCH(...) __builtin_prefetch(__VA_ARGS__)
#else
#    define MATCHA_PREFETCH(...)
#endif

#endif // !MATCHA_UTILS_OPERATOR_H
