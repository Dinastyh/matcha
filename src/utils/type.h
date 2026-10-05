#ifndef MATCHA_UTILS_TYPE_H
#define MATCHA_UTILS_TYPE_H

#include <stddef.h>
#include <stdint.h>

/* matcha_-prefixed aliases: short generic names (u8, u32, ...) are prime
 * collision candidates with consumer code, so they stay namespaced even
 * though this header is internal. */

typedef uint8_t matcha_u8;
typedef uint16_t matcha_u16;
typedef uint32_t matcha_u32;
typedef uint64_t matcha_u64;

typedef int8_t matcha_i8;
typedef int16_t matcha_i16;
typedef int32_t matcha_i32;
typedef int64_t matcha_i64;

#endif // !MATCHA_UTILS_TYPE_H
