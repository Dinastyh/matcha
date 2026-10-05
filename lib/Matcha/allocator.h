#ifndef MATCHA_ALLOCATOR_H
#define MATCHA_ALLOCATOR_H

#include <stddef.h>

#include "Matcha/err.h"
#include "Matcha/export.h"

#ifdef __cplusplus
extern "C"
{
#endif

    /* Custom memory allocator used internally by the library.
     * All four callbacks are required. */
    typedef struct matcha_allocator
    {
        void *(*malloc)(size_t size);
        void (*free)(void *ptr);
        void *(*calloc)(size_t n, size_t size);
        void *(*realloc)(void *ptr, size_t size);
    } matcha_allocator_t;

    /* Install a custom allocator (copied). All four callbacks must be set,
     * otherwise MATCHA_INVALID_PARAMETERS is returned and nothing changes.
     * Not thread-safe: install before creating any matcha object. */
    MATCHA_API matcha_error_t
    matcha_set_allocator(const matcha_allocator_t *allocator);

    /* Allocator currently in use. */
    MATCHA_API const matcha_allocator_t *matcha_get_allocator(void);

    /* Built-in libc allocator, e.g. to restore defaults:
     * matcha_set_allocator(matcha_get_default_allocator()). */
    MATCHA_API const matcha_allocator_t *matcha_get_default_allocator(void);

#ifdef __cplusplus
}
#endif

#endif // !MATCHA_ALLOCATOR_H
