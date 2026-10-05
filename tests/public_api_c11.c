/* Consumer-facing headers must compile and link as plain C11. */
#include "Matcha/matcha.h"

int main(void)
{
    /* Allocator interface */
    if (matcha_set_allocator(NULL) != MATCHA_INVALID_PARAMETERS)
        return 1;
    if (matcha_set_allocator(matcha_get_default_allocator())
        != MATCHA_SUCCESS)
        return 1;
    if (!matcha_get_allocator())
        return 1;

    matcha_spm_db_t *db = matcha_spm_db_create();
    matcha_spm_db_destroy(db);

    return 0;
}
