#ifndef MATCHA_ALLOCATOR_INTERNAL_H
#define MATCHA_ALLOCATOR_INTERNAL_H

/* Internal shim. The public allocator interface lives in Matcha/allocator.h. */

#include "Matcha/allocator.h"

/* Hidden global holding the allocator currently in use. */
extern matcha_allocator_t matcha_allocator;

#endif // !MATCHA_ALLOCATOR_INTERNAL_H
