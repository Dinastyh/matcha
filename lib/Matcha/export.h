#ifndef MATCHA_EXPORT_H
#define MATCHA_EXPORT_H

/* Symbol export policy: everything is hidden by default
 * (gnu_symbol_visibility: 'hidden'); only symbols marked MATCHA_API
 * are exported from the shared library. */

#if defined(_WIN32) || defined(__CYGWIN__)
#  ifdef MATCHA_BUILDING
#    define MATCHA_API __declspec(dllexport)
#  else
#    define MATCHA_API __declspec(dllimport)
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define MATCHA_API __attribute__((visibility("default")))
#else
#  define MATCHA_API
#endif

#endif // !MATCHA_EXPORT_H
