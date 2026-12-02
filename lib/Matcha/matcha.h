#ifndef MATCHA_H
#define MATCHA_H

#include "Matcha/allocator.h"
#include "Matcha/err.h"
#include "Matcha/export.h"
#include "Matcha/spm.h"
#include "Matcha/version.h"

#ifdef __cplusplus
extern "C"
{
#endif

    MATCHA_API matcha_error_t matcha_init(void);

    MATCHA_API const char *matcha_version(void);

#ifdef __cplusplus
}
#endif

#endif // !MATCHA_H
