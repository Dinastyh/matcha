#include <criterion/criterion.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "Matcha/matcha.h"

#define TEST_MAX_EVENTS 512u

typedef struct
{
    size_t from;
    size_t to;
    uint32_t id;
    matcha_spm_flags_t flags;
} test_event_t;

static test_event_t test_events[TEST_MAX_EVENTS];
static size_t test_event_count;
static const void *test_expected_context;

/* When non-zero, the recorder returns non-zero once this many events
 * were delivered, which matcha_scan() must treat as a scan denial. */
static size_t test_stop_after;

static void test_reset_events(const void *expected_context)
{
    test_event_count = 0;
    test_stop_after = 0;
    test_expected_context = expected_context;
}

static int test_record_event(uint32_t id,
                             size_t from,
                             size_t to,
                             matcha_spm_flags_t flags,
                             void *context)
{
    if (test_event_count < TEST_MAX_EVENTS)
    {
        test_event_t *event = &test_events[test_event_count++];
        event->id = id;
        event->from = from;
        event->to = to;
        event->flags = flags;
    }
    cr_assert_eq(context,
                 test_expected_context,
                 "handler received an unexpected context");
    if (test_stop_after != 0 && test_event_count >= test_stop_after)
        return 1;
    return 0;
}

/* ------------------------------------------------------------------ */
/* Deterministic PRNG + brute-force oracle                            */
/* ------------------------------------------------------------------ */

static uint32_t test_rng_state = 1u;

static void test_rng_seed(uint32_t seed)
{
    test_rng_state = seed != 0 ? seed : 1u;
}

static uint8_t test_rng_byte(void)
{
    test_rng_state = test_rng_state * 1664525u + 1013904223u;
    return (uint8_t)(test_rng_state >> 24u);
}

static void test_rng_fill(uint8_t *buffer, size_t len)
{
    for (size_t i = 0; i < len; i++)
        buffer[i] = test_rng_byte();
}

static size_t test_reference_scan(const uint8_t *data,
                                  size_t data_len,
                                  const uint8_t *needle,
                                  size_t needle_len,
                                  bool case_insensitive,
                                  size_t *starts,
                                  size_t max_starts)
{
    size_t found = 0;

    if (needle_len == 0 || needle_len > data_len)
        return 0;

    for (size_t i = 0; i + needle_len <= data_len; i++)
    {
        size_t j;

        for (j = 0; j < needle_len; j++)
        {
            const uint8_t data_byte =
                case_insensitive ? (uint8_t)(data[i + j] & 0xDFu) : data[i + j];
            const uint8_t needle_byte =
                case_insensitive ? (uint8_t)(needle[j] & 0xDFu) : needle[j];

            if (data_byte != needle_byte)
                break;
        }
        if (j < needle_len)
            continue;
        if (found < max_starts)
            starts[found] = i;
        found++;
    }
    return found;
}

static void test_check_scan_flags(const uint8_t *needle,
                                  size_t needle_len,
                                  const uint8_t *data,
                                  size_t data_len,
                                  uint32_t id,
                                  matcha_spm_flags_t flags)
{
    size_t starts[TEST_MAX_EVENTS];
    size_t expected;
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db, "matcha_spm_db_create() returned NULL");
    cr_assert_eq(matcha_compile(db, needle_len, needle, id, flags),
                 MATCHA_SUCCESS,
                 "matcha_compile() failed");

    test_reset_events(NULL);
    cr_assert_eq(matcha_scan(db, data_len, data, test_record_event, NULL),
                 MATCHA_SUCCESS,
                 "matcha_scan() failed");

    expected = test_reference_scan(data,
                                   data_len,
                                   needle,
                                   needle_len,
                                   flags == MATCHA_SPM_CASE_INSENSITIVE,
                                   starts,
                                   TEST_MAX_EVENTS);
    cr_assert_eq(test_event_count,
                 expected,
                 "wrong event count (needle_len=%zu, data_len=%zu)",
                 needle_len,
                 data_len);
    for (size_t i = 0; i < expected; i++)
    {
        cr_assert_eq(
            test_events[i].from, starts[i], "wrong match offset at #%zu", i);
        cr_assert_eq(test_events[i].to,
                     starts[i] + needle_len,
                     "wrong match end at #%zu",
                     i);
        cr_assert_eq(test_events[i].id, id, "wrong id at #%zu", i);
        cr_assert_eq(test_events[i].flags, flags, "wrong flags at #%zu", i);
    }

    matcha_spm_db_destroy(db);
}

static void test_check_scan(const uint8_t *needle,
                            size_t needle_len,
                            const uint8_t *data,
                            size_t data_len,
                            uint32_t id)
{
    test_check_scan_flags(
        needle, needle_len, data, data_len, id, MATCHA_SPM_NO_FLAGS);
}

/* ------------------------------------------------------------------ */
/* Database lifecycle                                                  */
/* ------------------------------------------------------------------ */

TestSuite(spm_db);

Test(spm_db, create_returns_handle)
{
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db, "matcha_spm_db_create() returned NULL");
    matcha_spm_db_destroy(db);
}

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_db, destroy_null_is_noop)
{
    matcha_spm_db_destroy(NULL);
}
#endif

Test(spm_db, destroy_uncompiled_db)
{
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    matcha_spm_db_destroy(db);
}

/* ------------------------------------------------------------------ */
/* matcha_compile() parameter validation                               */
/* ------------------------------------------------------------------ */

TestSuite(spm_compile);

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_compile, rejects_null_db)
{
    cr_assert_eq(
        matcha_compile(NULL, 3, (const uint8_t *)"abc", 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_INVALID_PARAMETERS);
}
#endif

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_compile, rejects_null_pattern)
{
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(matcha_compile(db, 3, NULL, 1, MATCHA_SPM_NO_FLAGS),
                 MATCHA_INVALID_PARAMETERS);
    matcha_spm_db_destroy(db);
}
#endif

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_compile, rejects_empty_pattern)
{
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, 0, (const uint8_t *)"", 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_INVALID_PARAMETERS);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, 3, (const uint8_t *)"abc", test_record_event, NULL),
        MATCHA_INVALID_PARAMETERS);
    cr_assert_eq(test_event_count, 0u);
    matcha_spm_db_destroy(db);
}
#endif

/* ------------------------------------------------------------------ */
/* matcha_init() dispatch                                              */
/* ------------------------------------------------------------------ */

TestSuite(spm_dispatch);

Test(spm_dispatch, init_resolves_dispatch)
{
    cr_assert_eq(matcha_init(), MATCHA_SUCCESS);
}

/* ------------------------------------------------------------------ */
/* matcha_scan() parameter validation                                  */
/* ------------------------------------------------------------------ */

TestSuite(spm_scan);

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_scan, scan_without_pattern)
{
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, 3, (const uint8_t *)"abc", test_record_event, NULL),
        MATCHA_INVALID_PARAMETERS);
    cr_assert_eq(test_event_count, 0u);
    matcha_spm_db_destroy(db);
}
#endif

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_scan, rejects_null_db)
{
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(NULL, 3, (const uint8_t *)"abc", test_record_event, NULL),
        MATCHA_INVALID_PARAMETERS);
    cr_assert_eq(test_event_count, 0u);
}
#endif

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_scan, rejects_null_data)
{
    static const uint8_t needle[] = "abc";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    test_reset_events(NULL);
    cr_assert_eq(matcha_scan(db, 3, NULL, test_record_event, NULL),
                 MATCHA_INVALID_PARAMETERS);
    cr_assert_eq(test_event_count, 0u);
    matcha_spm_db_destroy(db);
}
#endif

#ifndef MATCHA_NO_PARAM_CHECKS
Test(spm_scan, rejects_null_handler)
{
    static const uint8_t needle[] = "abc";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    cr_assert_eq(matcha_scan(db, 3, (const uint8_t *)"abc", NULL, NULL),
                 MATCHA_INVALID_PARAMETERS);
    matcha_spm_db_destroy(db);
}
#endif

Test(spm_scan, buffer_shorter_than_pattern)
{
    static const uint8_t needle[] = "needle";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, 3, (const uint8_t *)"abc", test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 0u);
    matcha_spm_db_destroy(db);
}

Test(spm_scan, empty_buffer)
{
    static const uint8_t needle[] = "abc";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, 0, (const uint8_t *)"abc", test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 0u);
    matcha_spm_db_destroy(db);
}

Test(spm_scan, no_match)
{
    static const uint8_t data[] = "The quick brown fox jumps over the lazy dog";

    test_check_scan((const uint8_t *)"zebra", 5, data, sizeof(data) - 1, 1);
}

/* ------------------------------------------------------------------ */
/* Matching semantics                                                  */
/* ------------------------------------------------------------------ */

Test(spm_scan, context_and_metadata_propagated)
{
    static const uint8_t data[] = "matcha matcha";
    static const uint8_t needle[] = "matcha";
    int context_sentinel = 0;
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(matcha_compile(db,
                                sizeof(needle) - 1,
                                needle,
                                0x1357u,
                                MATCHA_SPM_CASE_INSENSITIVE),
                 MATCHA_SUCCESS);
    test_reset_events(&context_sentinel);
    cr_assert_eq(
        matcha_scan(
            db, sizeof(data) - 1, data, test_record_event, &context_sentinel),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 2u);
    cr_assert_eq(test_events[0].from, (size_t)0);
    cr_assert_eq(test_events[0].to, (size_t)6);
    cr_assert_eq(test_events[1].from, (size_t)7);
    cr_assert_eq(test_events[1].to, (size_t)13);
    for (size_t i = 0; i < test_event_count; i++)
    {
        cr_assert_eq(test_events[i].id, 0x1357u);
        cr_assert_eq(test_events[i].flags, MATCHA_SPM_CASE_INSENSITIVE);
    }
    matcha_spm_db_destroy(db);
}

Test(spm_scan, match_at_start_and_end)
{
    uint8_t data[40];
    memset(data, 'q', sizeof(data));
    memcpy(data, (const uint8_t *)"abcd", 4);
    memcpy(data + sizeof(data) - 4, (const uint8_t *)"abcd", 4);
    test_check_scan((const uint8_t *)"abcd", 4, data, sizeof(data), 42);
}

Test(spm_scan, exact_fit_buffer)
{
    test_check_scan(
        (const uint8_t *)"capture", 7, (const uint8_t *)"capture", 7, 1);
}

Test(spm_scan, overlapping_matches)
{
    test_check_scan((const uint8_t *)"aa", 2, (const uint8_t *)"aaaaa", 5, 1);
}

Test(spm_scan, one_byte_needle)
{
    test_check_scan((const uint8_t *)"z", 1, (const uint8_t *)"xzxzzx", 6, 1);
}

Test(spm_scan, two_byte_needle)
{
    test_check_scan((const uint8_t *)"ab", 2, (const uint8_t *)"abab ab", 7, 1);
}

Test(spm_scan, recompile_replaces_pattern)
{
    static const uint8_t data_alpha[] = "--alpha--";
    static const uint8_t data_beta[] = "..beta..";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);

    /* First pattern matches. */
    cr_assert_eq(
        matcha_compile(db, 5, (const uint8_t *)"alpha", 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(
            db, sizeof(data_alpha) - 1, data_alpha, test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 1u);
    cr_assert_eq(test_events[0].from, (size_t)2);
    cr_assert_eq(test_events[0].to, (size_t)7);
    cr_assert_eq(test_events[0].id, 1u);

    /* Second compile replaces it: "alpha" is no longer tracked. */
    cr_assert_eq(
        matcha_compile(db, 4, (const uint8_t *)"beta", 2, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);
    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(
            db, sizeof(data_alpha) - 1, data_alpha, test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 0u, "stale pattern must not match");

    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(
            db, sizeof(data_beta) - 1, data_beta, test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, 1u);
    cr_assert_eq(test_events[0].from, (size_t)2);
    cr_assert_eq(test_events[0].to, (size_t)6);
    cr_assert_eq(test_events[0].id, 2u);

    matcha_spm_db_destroy(db);
}

Test(spm_scan, scan_is_repeatable)
{
    static const uint8_t data[] = "foo boo oo";
    static const uint8_t expected_from[] = { 1, 5, 8 };
    static const uint8_t needle[] = "oo";
    matcha_spm_db_t *db = matcha_spm_db_create();
    size_t first_count;

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 1, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);

    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, sizeof(data) - 1, data, test_record_event, NULL),
        MATCHA_SUCCESS);
    first_count = test_event_count;
    cr_assert_eq(first_count, sizeof(expected_from) / sizeof(expected_from[0]));

    test_reset_events(NULL);
    cr_assert_eq(
        matcha_scan(db, sizeof(data) - 1, data, test_record_event, NULL),
        MATCHA_SUCCESS);
    cr_assert_eq(test_event_count, first_count);
    for (size_t i = 0; i < first_count; i++)
    {
        cr_assert_eq(test_events[i].from, expected_from[i]);
    }

    matcha_spm_db_destroy(db);
}

Test(spm_scan, handler_termination)
{
    static const uint8_t data[] = "aXaXaXa";
    static const uint8_t needle[] = "aX";
    matcha_spm_db_t *db = matcha_spm_db_create();

    cr_assert_not_null(db);
    cr_assert_eq(
        matcha_compile(db, sizeof(needle) - 1, needle, 9, MATCHA_SPM_NO_FLAGS),
        MATCHA_SUCCESS);

    test_reset_events(NULL);
    test_stop_after = 1;
    cr_assert_eq(
        matcha_scan(db, sizeof(data) - 1, data, test_record_event, NULL),
        MATCHA_CANT_MATCH_DENIED);
    cr_assert_eq(test_event_count, 1u);
    cr_assert_eq(test_events[0].from, (size_t)0);

    test_reset_events(NULL);
    test_stop_after = 2;
    cr_assert_eq(
        matcha_scan(db, sizeof(data) - 1, data, test_record_event, NULL),
        MATCHA_CANT_MATCH_DENIED);
    cr_assert_eq(test_event_count, 2u);
    cr_assert_eq(test_events[0].from, (size_t)0);
    cr_assert_eq(test_events[1].from, (size_t)2);

    matcha_spm_db_destroy(db);
}

/* ------------------------------------------------------------------ */
/* AVX2 read-window edge cases                                         */
/* ------------------------------------------------------------------ */

Test(spm_scan, pattern_straddling_two_read_windows)
{
    static const size_t offsets[] = {
        0, 1, 15, 16, 17, 24, 30, 31, 32, 33, 47, 48, 49, 63, 64, 65, 127, 144,
    };
    static const uint8_t needle[] = "Matcha-AVX2-SPM!";
    uint8_t data[160];

    for (size_t o = 0; o < sizeof(offsets) / sizeof(offsets[0]); o++)
    {
        test_rng_seed(0xC0FFEE00u + (uint32_t)offsets[o]);
        test_rng_fill(data, sizeof(data));
        memcpy(data + offsets[o], needle, sizeof(needle) - 1);
        test_check_scan(needle, sizeof(needle) - 1, data, sizeof(data), 7);
    }
}

Test(spm_scan, pattern_longer_than_read_window)
{
    uint8_t data[128];
    uint8_t needle[40];

    for (size_t i = 0; i < sizeof(needle); i++)
        needle[i] = (uint8_t)(0x80u + i);

    test_rng_seed(0xB16B00B5u);
    test_rng_fill(data, sizeof(data));
    memcpy(data + 25, needle, sizeof(needle));
    test_check_scan(needle, sizeof(needle), data, sizeof(data), 3);
}

Test(spm_scan, saturated_buffer)
{
    uint8_t data[100];

    memset(data, 'a', sizeof(data));
    test_check_scan((const uint8_t *)"aa", 2, data, sizeof(data), 1);
    test_check_scan((const uint8_t *)"a", 1, data, sizeof(data), 1);
}

Test(spm_scan, randomized_matches_reference)
{
    static const size_t sizes[] = {
        1,  2,  3,  15, 16, 17,  31,  32,  33,  47,
        48, 63, 64, 65, 96, 127, 128, 129, 255, 320,
    };
    static const size_t boundaries[] = { 32, 64 };
    uint8_t data[320];
    uint8_t needle[8];

    for (size_t s = 0; s < sizeof(sizes) / sizeof(sizes[0]); s++)
    {
        const size_t data_len = sizes[s];

        for (size_t needle_len = 1;
             needle_len <= sizeof(needle) && needle_len <= data_len;
             needle_len++)
        {
            test_rng_seed((uint32_t)(data_len * 131u + needle_len * 7u + 1u));
            test_rng_fill(data, data_len);
            test_rng_fill(needle, needle_len);
            test_check_scan(needle, needle_len, data, data_len, 5);

            for (size_t b = 0; b < sizeof(boundaries) / sizeof(boundaries[0]);
                 b++)
            {
                const size_t boundary = boundaries[b];

                if (needle_len > boundary || boundary > data_len)
                    continue;

                /* Ends exactly on the boundary. */
                test_rng_fill(data, data_len);
                memcpy(data + boundary - needle_len, needle, needle_len);
                test_check_scan(needle, needle_len, data, data_len, 5);

                /* Straddles the boundary. */
                if (boundary - needle_len + 1 + needle_len <= data_len)
                {
                    test_rng_fill(data, data_len);
                    memcpy(
                        data + boundary - needle_len + 1, needle, needle_len);
                    test_check_scan(needle, needle_len, data, data_len, 5);
                }
            }
        }
    }
}

Test(spm_scan, dense_hostile_matches_reference)
{
    static const size_t needle_sizes[] = {
        1, 2, 3, 15, 16, 17, 31, 32, 33, 64
    };
    uint8_t data[256];
    uint8_t needle[64];

    for (size_t s = 0; s < sizeof(needle_sizes) / sizeof(needle_sizes[0]); s++)
    {
        const size_t needle_len = needle_sizes[s];

        test_rng_seed((uint32_t)(needle_len * 31u + 7u));
        test_rng_fill(needle, needle_len);

        /* Periodic needle: every position passes a naive prefix/suffix
         * filter, the worst case for the scan window loop. */
        if (needle_len == 16)
        {
            for (size_t i = 0; i < needle_len; i++)
                needle[i] = (uint8_t)('a' + (i & 1u));
        }

        /* Dense: half of the bytes are the needle's first or last byte,
         * so a large fraction of window positions passes the filter. */
        for (size_t i = 0; i < sizeof(data); i++)
            data[i] = (i & 1u) == 0 ? needle[0] : needle[needle_len - 1];
        test_check_scan(needle, needle_len, data, sizeof(data), 7);

        memcpy(data + sizeof(data) - needle_len, needle, needle_len);
        test_check_scan(needle, needle_len, data, sizeof(data), 7);

        /* Hostile: the needle repeated with one byte flipped per period,
         * so almost every window position passes the filter. */
        const size_t flip_index = needle_len / 2;
        for (size_t i = 0; i < sizeof(data); i++)
        {
            const size_t unit = i % needle_len;
            data[i] = unit == flip_index ? (uint8_t)(needle[unit] ^ 0x5Au)
                                         : needle[unit];
        }
        test_check_scan(needle, needle_len, data, sizeof(data), 7);

        memcpy(data + sizeof(data) - needle_len, needle, needle_len);
        test_check_scan(needle, needle_len, data, sizeof(data), 7);
    }
}

Test(spm_scan, all_equal_byte_needles)
{
    static const size_t needle_sizes[] = { 2, 3, 15, 16, 17, 31, 32, 33, 64 };
    uint8_t data[256];
    uint8_t needle[64];

    for (size_t s = 0; s < sizeof(needle_sizes) / sizeof(needle_sizes[0]); s++)
    {
        const size_t needle_len = needle_sizes[s];

        memset(needle, 'q', needle_len);

        memset(data, 'q', sizeof(data));
        test_check_scan(needle, needle_len, data, sizeof(data), 4);

        memset(data, 'q', sizeof(data));
        data[100] = 'x';
        data[200] = 'x';
        test_check_scan(needle, needle_len, data, sizeof(data), 4);

        test_rng_seed((uint32_t)(needle_len * 17u + 3u));
        test_rng_fill(data, sizeof(data));
        memcpy(data + 128, needle, needle_len);
        test_check_scan(needle, needle_len, data, sizeof(data), 4);
    }
}

Test(spm_scan, same_first_and_last_byte_needles)
{
    static const size_t needle_sizes[] = { 2, 3, 15, 16, 17, 31, 32, 33, 64 };
    uint8_t data[256];
    uint8_t needle[64];

    for (size_t s = 0; s < sizeof(needle_sizes) / sizeof(needle_sizes[0]); s++)
    {
        const size_t needle_len = needle_sizes[s];

        test_rng_seed((uint32_t)(needle_len * 23u + 11u));
        test_rng_fill(needle, needle_len);
        needle[needle_len - 1] = needle[0];

        memset(data, (int)needle[0], sizeof(data));
        test_check_scan(needle, needle_len, data, sizeof(data), 6);

        test_rng_seed((uint32_t)(needle_len * 29u + 5u));
        test_rng_fill(data, sizeof(data));
        memcpy(data + 100, needle, needle_len);
        test_check_scan(needle, needle_len, data, sizeof(data), 6);
    }
}

/* ------------------------------------------------------------------ */
/* Case-insensitive matching                                           */
/* ------------------------------------------------------------------ */

Test(spm_scan, case_insensitive_mixed_case)
{
    static const uint8_t data[] = "Hello World! hello world HeLLo WoRLd";
    static const uint8_t needle[] = "hello world";

    test_check_scan_flags(needle,
                          sizeof(needle) - 1,
                          data,
                          sizeof(data) - 1,
                          7,
                          MATCHA_SPM_CASE_INSENSITIVE);
}

Test(spm_scan, case_insensitive_digits_and_symbols)
{
    static const uint8_t data[] = "abc123 ABC123 abC-12:3 ABc_123 x9Y9z";
    static const uint8_t needle[] = "aBc123";

    test_check_scan_flags(needle,
                          sizeof(needle) - 1,
                          data,
                          sizeof(data) - 1,
                          3,
                          MATCHA_SPM_CASE_INSENSITIVE);
}

Test(spm_scan, case_insensitive_lengths_and_boundaries)
{
    static const size_t needle_sizes[] = { 1,  2,  3,  15, 16, 17, 31,
                                           32, 33, 47, 48, 63, 64 };
    static const size_t boundaries[] = { 32, 64 };
    uint8_t data[320];
    uint8_t needle[64];

    for (size_t s = 0; s < sizeof(needle_sizes) / sizeof(needle_sizes[0]); s++)
    {
        const size_t needle_len = needle_sizes[s];

        test_rng_seed((uint32_t)(needle_len * 131u + 9u));
        test_rng_fill(data, sizeof(data));
        test_rng_fill(needle, needle_len);
        test_check_scan_flags(needle,
                              needle_len,
                              data,
                              sizeof(data),
                              5,
                              MATCHA_SPM_CASE_INSENSITIVE);

        for (size_t b = 0; b < sizeof(boundaries) / sizeof(boundaries[0]); b++)
        {
            const size_t boundary = boundaries[b];

            if (needle_len > boundary || boundary > sizeof(data))
                continue;

            /* Case-flipped copy ends exactly on the boundary. */
            test_rng_seed((uint32_t)(needle_len * 17u + boundary));
            test_rng_fill(data, sizeof(data));
            for (size_t j = 0; j < needle_len; j++)
                data[boundary - needle_len + j] = (uint8_t)(needle[j] ^ 0x20u);
            test_check_scan_flags(needle,
                                  needle_len,
                                  data,
                                  sizeof(data),
                                  5,
                                  MATCHA_SPM_CASE_INSENSITIVE);

            /* Case-flipped copy straddles the boundary. */
            if (boundary + needle_len <= sizeof(data))
            {
                test_rng_seed((uint32_t)(needle_len * 23u + boundary));
                test_rng_fill(data, sizeof(data));
                for (size_t j = 0; j < needle_len; j++)
                    data[boundary - needle_len + 1 + j] =
                        (uint8_t)(needle[j] ^ 0x20u);
                test_check_scan_flags(needle,
                                      needle_len,
                                      data,
                                      sizeof(data),
                                      5,
                                      MATCHA_SPM_CASE_INSENSITIVE);
            }
        }
    }
}

Test(spm_scan, case_insensitive_dense_hostile_matches_reference)
{
    static const size_t needle_sizes[] = {
        1, 2, 3, 15, 16, 17, 31, 32, 33, 64
    };
    uint8_t data[256];
    uint8_t needle[64];

    for (size_t s = 0; s < sizeof(needle_sizes) / sizeof(needle_sizes[0]); s++)
    {
        const size_t needle_len = needle_sizes[s];

        test_rng_seed((uint32_t)(needle_len * 31u + 13u));
        test_rng_fill(needle, needle_len);

        if (needle_len == 16)
        {
            for (size_t i = 0; i < needle_len; i++)
                needle[i] = (uint8_t)('a' + (i & 1u));
        }

        for (size_t i = 0; i < sizeof(data); i++)
            data[i] = (i & 1u) == 0 ? needle[0] : needle[needle_len - 1];
        test_check_scan_flags(needle,
                              needle_len,
                              data,
                              sizeof(data),
                              7,
                              MATCHA_SPM_CASE_INSENSITIVE);

        memcpy(data + sizeof(data) - needle_len, needle, needle_len);
        test_check_scan_flags(needle,
                              needle_len,
                              data,
                              sizeof(data),
                              7,
                              MATCHA_SPM_CASE_INSENSITIVE);

        const size_t flip_index = needle_len / 2;
        for (size_t i = 0; i < sizeof(data); i++)
        {
            const size_t unit = i % needle_len;
            data[i] = unit == flip_index ? (uint8_t)(needle[unit] ^ 0x5Au)
                                         : needle[unit];
        }
        test_check_scan_flags(needle,
                              needle_len,
                              data,
                              sizeof(data),
                              7,
                              MATCHA_SPM_CASE_INSENSITIVE);

        memcpy(data + sizeof(data) - needle_len, needle, needle_len);
        test_check_scan_flags(needle,
                              needle_len,
                              data,
                              sizeof(data),
                              7,
                              MATCHA_SPM_CASE_INSENSITIVE);
    }
}