#include "allocator.h"

#include <stdlib.h>

/* Built-in allocator backed by libc (see matcha_get_default_allocator()). */
static const matcha_allocator_t matcha_default_allocator = {
    .malloc = malloc,
    .free = free,
    .calloc = calloc,
    .realloc = realloc,
};

/* Allocator in use. Swapping is not thread-safe (documented in the API). */
matcha_allocator_t matcha_allocator = {
    .malloc = malloc,
    .free = free,
    .calloc = calloc,
    .realloc = realloc,
};

matcha_error_t matcha_set_allocator(const matcha_allocator_t *allocator)
{
    if (!allocator || !allocator->malloc || !allocator->free
        || !allocator->calloc || !allocator->realloc)
        return MATCHA_INVALID_PARAMETERS;

    matcha_allocator = *allocator;

    return MATCHA_SUCCESS;
}

const matcha_allocator_t *matcha_get_allocator(void)
{
    return &matcha_allocator;
}

const matcha_allocator_t *matcha_get_default_allocator(void)
{
    return &matcha_default_allocator;
}
