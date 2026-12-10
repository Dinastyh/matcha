#include <algorithm>
#include <benchmark/benchmark.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#if defined(__GLIBC__)
#    include <malloc.h>
#endif

#include "Matcha/matcha.h"

#ifdef MATCHA_HAVE_VECTORSCAN
#    include <hs.h>
#endif

#ifdef MATCHA_HAVE_STRINGZILLA
#    include <stringzilla/find.h>
#    include <stringzilla/utf8_uncased.h>
#endif

namespace
{
    constexpr uint32_t bench_needle_id = 1u;
    constexpr uint32_t bench_rng_multiplier = 1664525u;
    constexpr uint32_t bench_rng_addend = 1013904223u;
    constexpr uint32_t bench_data_seed = 0x1a2b3c4du;
    constexpr uint32_t bench_needle_seed = 0x7f3e91b8u;
    constexpr uint32_t bench_max_attempts = 256u;
    constexpr size_t bench_default_needle_len = 16u;
    constexpr size_t bench_default_data_len = 1u << 16u;
    constexpr size_t bench_offensive_data_len = 1u << 20u;

    /* mirrors MATCHA_SPM_CASE_FOLD_MASK (src/spm/spm_match.h): CI equality
     * means the two bytes differ at most in bit 5 */
    constexpr uint8_t bench_case_fold_mask = 0xDFu;

    enum class bench_data_kind
    {
        random,
        hostile,
        dense,
        flood,
        many_hits
    };

    struct bench_rng
    {
        uint32_t state;

        explicit bench_rng(uint32_t seed)
            : state(seed != 0 ? seed : 1u)
        {}

        uint8_t next_byte()
        {
            state = state * bench_rng_multiplier + bench_rng_addend;
            return static_cast<uint8_t>(state % 255u + 1u);
        }
    };

    struct bench_dataset
    {
        std::vector<uint8_t> data;
        std::vector<uint8_t> needle;
        size_t data_len;
        size_t needle_len;
        size_t hits;
    };

    std::vector<uint8_t> bench_make_bytes(size_t len, uint32_t seed)
    {
        bench_rng rng(seed);
        std::vector<uint8_t> bytes(len);
        for (size_t i = 0; i < len; i++)
            bytes[i] = rng.next_byte();
        return bytes;
    }

    size_t bench_count_hits(const std::vector<uint8_t> &data,
                            size_t data_len,
                            const std::vector<uint8_t> &needle,
                            size_t needle_len,
                            bool case_insensitive)
    {
        std::vector<uint8_t> haystack(
            data.begin(), data.begin() + static_cast<std::ptrdiff_t>(data_len));
        std::vector<uint8_t> pattern(
            needle.begin(),
            needle.begin() + static_cast<std::ptrdiff_t>(needle_len));
        if (case_insensitive)
        {
            for (auto &byte : haystack)
                byte &= bench_case_fold_mask;
            for (auto &byte : pattern)
                byte &= bench_case_fold_mask;
        }
        const auto last = haystack.end();
        const auto needle_last = pattern.end();
        auto begin = haystack.begin();
        size_t hits = 0;
        while ((begin = std::search(begin, last, pattern.begin(), needle_last))
               != last)
        {
            hits++;
            begin++;
        }
        return hits;
    }

    bench_dataset bench_place_needle_at_end(bench_dataset set)
    {
        std::copy_n(
            set.needle.begin(),
            set.needle_len,
            set.data.begin()
                + static_cast<std::ptrdiff_t>(set.data_len - set.needle_len));
        return set;
    }

    bool bench_ci_collides(uint8_t byte,
                           const std::vector<uint8_t> &needle,
                           size_t needle_len)
    {
        for (size_t k = 0; k < needle_len; k++)
        {
            if ((byte & bench_case_fold_mask)
                == (needle[k] & bench_case_fold_mask))
                return true;
        }
        return false;
    }

    bench_dataset bench_make_random_dataset(size_t data_len,
                                            size_t needle_len,
                                            bool place_at_end,
                                            bool case_insensitive)
    {
        const size_t expected_hits = place_at_end ? 1u : 0u;
        for (uint32_t attempt = 0; attempt < bench_max_attempts; attempt++)
        {
            bench_dataset set;
            set.data_len = data_len;
            set.needle_len = needle_len;
            set.needle =
                bench_make_bytes(needle_len + 1, bench_needle_seed + attempt);
            set.needle[needle_len] = 0;
            set.data =
                bench_make_bytes(data_len + 1, bench_data_seed + attempt);
            set.data[data_len] = 0;
            if (needle_len == 1 && !case_insensitive)
            {
                const uint8_t forbidden = set.needle[0];
                const uint8_t replacement = static_cast<uint8_t>(
                    forbidden == 255u ? 1u : forbidden + 1u);
                for (size_t i = 0; i < data_len; i++)
                {
                    if (set.data[i] == forbidden)
                        set.data[i] = replacement;
                }
            }
            else if (case_insensitive && needle_len <= 2)
            {
                /* random 64 KiB data fold-matches a <=2-byte needle several
                 * times on average, so retries cannot reach zero hits; forbid
                 * every byte folding onto a needle byte up front */
                for (size_t i = 0; i < data_len; i++)
                {
                    if (!bench_ci_collides(set.data[i], set.needle, needle_len))
                        continue;
                    uint8_t replacement =
                        static_cast<uint8_t>(set.data[i] % 255u + 1u);
                    while (
                        bench_ci_collides(replacement, set.needle, needle_len))
                        replacement =
                            static_cast<uint8_t>(replacement % 255u + 1u);
                    set.data[i] = replacement;
                }
            }
            if (place_at_end)
                set = bench_place_needle_at_end(std::move(set));
            set.hits = bench_count_hits(
                set.data, data_len, set.needle, needle_len, case_insensitive);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_hostile_dataset(size_t data_len,
                                             size_t needle_len,
                                             bool place_at_end,
                                             bool case_insensitive)
    {
        const size_t expected_hits = place_at_end ? 1u : 0u;
        for (uint32_t attempt = 0; attempt < bench_max_attempts; attempt++)
        {
            bench_dataset set;
            set.data_len = data_len;
            set.needle_len = needle_len;
            set.needle =
                bench_make_bytes(needle_len + 1, bench_needle_seed + attempt);
            set.needle[needle_len] = 0;

            std::vector<uint8_t> flipped(needle_len);
            for (size_t k = 0; k < needle_len; k++)
                flipped[k] = static_cast<uint8_t>(
                    set.needle[k] == 255u ? 1u : set.needle[k] + 1u);

            std::vector<uint8_t> bytes(data_len + 1);
            for (size_t i = 0; i < data_len; i++)
            {
                const size_t unit_index = i % needle_len;
                const size_t flip_index = (i / needle_len) % needle_len;
                bytes[i] = unit_index == flip_index ? flipped[flip_index]
                                                    : set.needle[unit_index];
            }
            bytes[data_len] = 0;
            set.data = std::move(bytes);
            if (place_at_end)
                set = bench_place_needle_at_end(std::move(set));
            set.hits = bench_count_hits(
                set.data, data_len, set.needle, needle_len, case_insensitive);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_dense_dataset(size_t data_len,
                                           size_t needle_len,
                                           bool place_at_end,
                                           bool case_insensitive)
    {
        const size_t expected_hits = place_at_end ? 1u : 0u;
        for (uint32_t attempt = 0; attempt < bench_max_attempts; attempt++)
        {
            bench_dataset set;
            set.data_len = data_len;
            set.needle_len = needle_len;
            set.needle =
                bench_make_bytes(needle_len + 1, bench_needle_seed + attempt);
            set.needle[needle_len] = 0;

            bench_rng rng(bench_data_seed + attempt);
            const uint8_t symbols[4] = { set.needle[0],
                                         set.needle[needle_len - 1],
                                         rng.next_byte(),
                                         rng.next_byte() };
            std::vector<uint8_t> bytes(data_len + 1);
            for (size_t i = 0; i < data_len; i++)
                bytes[i] = symbols[rng.next_byte() & 3u];
            bytes[data_len] = 0;
            set.data = std::move(bytes);
            if (place_at_end)
                set = bench_place_needle_at_end(std::move(set));
            set.hits = bench_count_hits(
                set.data, data_len, set.needle, needle_len, case_insensitive);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_flood_dataset(size_t data_len, size_t needle_len)
    {
        bench_dataset set;
        set.data_len = data_len;
        set.needle_len = needle_len;
        set.needle.assign(needle_len, (uint8_t)'a');
        set.needle.push_back(0);
        set.data.assign(data_len, (uint8_t)'a');
        set.data.push_back(0);
        set.hits = data_len - needle_len + 1;
        return set;
    }

    bench_dataset bench_make_many_hits_dataset(size_t data_len,
                                               size_t needle_len,
                                               bool case_insensitive)
    {
        bench_dataset set;
        set.data_len = data_len;
        set.needle_len = needle_len;
        set.needle = bench_make_bytes(needle_len + 1, bench_needle_seed);
        set.needle[needle_len] = 0;
        set.data = bench_make_bytes(data_len + 1, bench_data_seed);
        set.data[data_len] = 0;

        const size_t stride = needle_len * 4;
        for (size_t pos = stride; pos + needle_len <= data_len; pos += stride)
            std::copy_n(set.needle.begin(),
                        needle_len,
                        set.data.begin() + static_cast<std::ptrdiff_t>(pos));
        set.hits = bench_count_hits(
            set.data, data_len, set.needle, needle_len, case_insensitive);
        return set;
    }

    void bench_check_first_hit(const bench_dataset &set,
                               bool present,
                               const char *hit,
                               const char *view,
                               size_t view_len)
    {
        if (present != (set.hits > 0))
            std::abort();
        if (present && set.hits == 1
            && hit
                != view
                    + static_cast<std::ptrdiff_t>(view_len - set.needle_len))
            std::abort();
    }

    size_t bench_count_matches_strstr(const char *view,
                                      size_t view_len,
                                      const char *needle,
                                      size_t needle_len)
    {
        size_t count = 0;
        const char *cur = view;
        const char *last_start = view + (view_len - needle_len);
        while (cur <= last_start)
        {
            const char *hit = std::strstr(cur, needle);
            if (hit == nullptr || hit > last_start)
                break;
            count++;
            cur = hit + 1;
        }
        return count;
    }

    bench_dataset bench_make_dataset(bench_data_kind kind,
                                     size_t data_len,
                                     size_t needle_len,
                                     bool place_at_end,
                                     bool case_insensitive)
    {
        if (kind == bench_data_kind::hostile)
            return bench_make_hostile_dataset(
                data_len, needle_len, place_at_end, case_insensitive);
        if (kind == bench_data_kind::dense)
            return bench_make_dense_dataset(
                data_len, needle_len, place_at_end, case_insensitive);
        if (kind == bench_data_kind::flood)
            return bench_make_flood_dataset(data_len, needle_len);
        if (kind == bench_data_kind::many_hits)
            return bench_make_many_hits_dataset(
                data_len, needle_len, case_insensitive);
        return bench_make_random_dataset(
            data_len, needle_len, place_at_end, case_insensitive);
    }

    int bench_record_event(uint32_t id,
                           size_t from,
                           size_t to,
                           matcha_spm_flags_t flags,
                           void *context)
    {
        (void)id;
        (void)from;
        (void)to;
        (void)flags;
        size_t *hits = static_cast<size_t *>(context);
        (*hits)++;
        return 0;
    }

    matcha_spm_db_t *bench_compile_db(const std::vector<uint8_t> &needle,
                                      size_t needle_len,
                                      bool case_insensitive)
    {
        const matcha_spm_flags_t flags = case_insensitive
            ? MATCHA_SPM_CASE_INSENSITIVE
            : MATCHA_SPM_NO_FLAGS;
        matcha_spm_db_t *db = matcha_spm_db_create();
        if (!db
            || matcha_compile(
                   db, needle_len, needle.data(), bench_needle_id, flags)
                != MATCHA_SUCCESS)
            std::abort();
        return db;
    }

    struct bench_alloc_stats
    {
        size_t allocations;
        size_t live_bytes;
        size_t peak_bytes;
    };

    bench_alloc_stats bench_alloc_current;

    size_t bench_alloc_usable(void *ptr)
    {
#if defined(__GLIBC__)
        return ptr != nullptr ? malloc_usable_size(ptr) : 0;
#else
        (void)ptr;
        return 0;
#endif
    }

    void bench_alloc_note(void *ptr)
    {
        const size_t usable = bench_alloc_usable(ptr);
        bench_alloc_current.allocations++;
        bench_alloc_current.live_bytes += usable;
        if (bench_alloc_current.live_bytes > bench_alloc_current.peak_bytes)
            bench_alloc_current.peak_bytes = bench_alloc_current.live_bytes;
    }

    void *bench_alloc_malloc(size_t size)
    {
        void *ptr = malloc(size);
        bench_alloc_note(ptr);
        return ptr;
    }

    void bench_alloc_free(void *ptr)
    {
        bench_alloc_current.live_bytes -= bench_alloc_usable(ptr);
        free(ptr);
    }

    void *bench_alloc_calloc(size_t n, size_t size)
    {
        void *ptr = calloc(n, size);
        bench_alloc_note(ptr);
        return ptr;
    }

    void *bench_alloc_realloc(void *ptr, size_t size)
    {
        const size_t old_usable = bench_alloc_usable(ptr);
        void *new_ptr = realloc(ptr, size);
        const size_t new_usable = bench_alloc_usable(new_ptr);
        bench_alloc_current.allocations++;
        bench_alloc_current.live_bytes += new_usable - old_usable;
        if (bench_alloc_current.live_bytes > bench_alloc_current.peak_bytes)
            bench_alloc_current.peak_bytes = bench_alloc_current.live_bytes;
        return new_ptr;
    }

    bool bench_measure_db_memory(const std::vector<uint8_t> &needle,
                                 size_t needle_len,
                                 bool case_insensitive,
                                 size_t *retained_bytes,
                                 size_t *peak_bytes)
    {
        static const matcha_allocator_t bench_alloc = { bench_alloc_malloc,
                                                        bench_alloc_free,
                                                        bench_alloc_calloc,
                                                        bench_alloc_realloc };

        const matcha_allocator_t *previous = matcha_get_allocator();
        bench_alloc_current = {};
        if (matcha_set_allocator(&bench_alloc) != MATCHA_SUCCESS)
            return false;

        matcha_spm_db_t *db = matcha_spm_db_create();
        const bool ok = db != nullptr
            && matcha_compile(db,
                              needle_len,
                              needle.data(),
                              bench_needle_id,
                              case_insensitive ? MATCHA_SPM_CASE_INSENSITIVE
                                               : MATCHA_SPM_NO_FLAGS)
                == MATCHA_SUCCESS;
        if (ok)
        {
            *retained_bytes = bench_alloc_current.live_bytes;
            *peak_bytes = bench_alloc_current.peak_bytes;
        }
        matcha_spm_db_destroy(db);
        if (matcha_set_allocator(previous) != MATCHA_SUCCESS)
            return false;
        return ok;
    }

    void bench_run_matcha(benchmark::State &state,
                          bench_data_kind kind,
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end,
                          size_t view_offset = 0,
                          bool case_insensitive = false)
    {
        const bench_dataset set = bench_make_dataset(
            kind, data_len, needle_len, place_at_end, case_insensitive);
        matcha_spm_db_t *db =
            bench_compile_db(set.needle, set.needle_len, case_insensitive);

        size_t db_bytes = 0;
        size_t compile_peak_bytes = 0;
        if (!bench_measure_db_memory(set.needle,
                                     set.needle_len,
                                     case_insensitive,
                                     &db_bytes,
                                     &compile_peak_bytes))
            std::abort();

        const size_t view_len = data_len - view_offset;
        const uint8_t *view = set.data.data() + view_offset;

        size_t reported = 0;
        if (matcha_scan(db, view_len, view, bench_record_event, &reported)
            != MATCHA_SUCCESS)
            std::abort();
        if (reported != set.hits)
            std::abort();

        state.counters["db_bytes"] =
            benchmark::Counter(static_cast<double>(db_bytes));
        state.counters["compile_peak_bytes"] =
            benchmark::Counter(static_cast<double>(compile_peak_bytes));
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            size_t hits = 0;
            matcha_scan(db, view_len, view, bench_record_event, &hits);
            benchmark::DoNotOptimize(hits);
        }

        matcha_spm_db_destroy(db);
        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(view_len));
    }

    void bench_run_compile_matcha(benchmark::State &state,
                                  bool case_insensitive)
    {
        const size_t needle_len = static_cast<size_t>(state.range(0));
        std::vector<uint8_t> needle =
            bench_make_bytes(needle_len + 1, bench_needle_seed);
        needle[needle_len] = 0;
        const matcha_spm_flags_t flags = case_insensitive
            ? MATCHA_SPM_CASE_INSENSITIVE
            : MATCHA_SPM_NO_FLAGS;

        matcha_spm_db_t *db = matcha_spm_db_create();
        if (db == nullptr
            || matcha_compile(
                   db, needle_len, needle.data(), bench_needle_id, flags)
                != MATCHA_SUCCESS)
            std::abort();

        for (auto &&_ : state)
        {
            matcha_error_t err = matcha_compile(
                db, needle_len, needle.data(), bench_needle_id, flags);
            benchmark::DoNotOptimize(err);
        }

        matcha_spm_db_destroy(db);
        state.SetItemsProcessed(static_cast<int64_t>(state.iterations()));
    }

    using bench_libc_find_fn = const char *(*)(const char *, const char *);
    using bench_libc_count_fn = size_t (*)(const char *,
                                           size_t,
                                           const char *,
                                           size_t);

    void bench_run_libc_find(benchmark::State &state,
                             bench_data_kind kind,
                             size_t data_len,
                             size_t needle_len,
                             bool place_at_end,
                             size_t view_offset,
                             bool case_insensitive,
                             bench_libc_find_fn find,
                             bench_libc_count_fn count_matches)
    {
        const bench_dataset set = bench_make_dataset(
            kind, data_len, needle_len, place_at_end, case_insensitive);
        const char *view =
            reinterpret_cast<const char *>(set.data.data()) + view_offset;
        const char *needle = reinterpret_cast<const char *>(set.needle.data());
        const size_t view_len = data_len - view_offset;

        if (set.hits > 1)
        {
            if (count_matches(view, view_len, needle, set.needle_len)
                != set.hits)
                std::abort();
        }
        else
        {
            const char *hit = find(view, needle);
            bench_check_first_hit(set, hit != nullptr, hit, view, view_len);
        }

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            if (set.hits > 1)
            {
                benchmark::DoNotOptimize(
                    count_matches(view, view_len, needle, set.needle_len));
            }
            else
            {
                benchmark::DoNotOptimize(find(view, needle));
            }
        }

        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(view_len));
    }

    void bench_run_strstr(benchmark::State &state,
                          bench_data_kind kind,
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end,
                          size_t view_offset = 0)
    {
        bench_run_libc_find(state,
                            kind,
                            data_len,
                            needle_len,
                            place_at_end,
                            view_offset,
                            false,
                            std::strstr,
                            bench_count_matches_strstr);
    }

#if defined(__GLIBC__)
    size_t bench_count_matches_strcasestr(const char *view,
                                          size_t view_len,
                                          const char *needle,
                                          size_t needle_len)
    {
        size_t count = 0;
        const char *cur = view;
        const char *last_start = view + (view_len - needle_len);
        while (cur <= last_start)
        {
            const char *hit = strcasestr(cur, needle);
            if (hit == nullptr || hit > last_start)
                break;
            count++;
            cur = hit + 1;
        }
        return count;
    }

    void bench_run_strcasestr(benchmark::State &state,
                              bench_data_kind kind,
                              size_t data_len,
                              size_t needle_len,
                              bool place_at_end,
                              size_t view_offset = 0)
    {
        bench_run_libc_find(state,
                            kind,
                            data_len,
                            needle_len,
                            place_at_end,
                            view_offset,
                            true,
                            strcasestr,
                            bench_count_matches_strcasestr);
    }
#endif
#ifdef MATCHA_HAVE_VECTORSCAN
    int bench_hs_record_event(unsigned int id,
                              unsigned long long from,
                              unsigned long long to,
                              unsigned int flags,
                              void *context)
    {
        (void)id;
        (void)from;
        (void)to;
        (void)flags;
        size_t *hits = static_cast<size_t *>(context);
        (*hits)++;
        return 0;
    }

    hs_database_t *bench_compile_hs(const std::vector<uint8_t> &needle,
                                    size_t needle_len,
                                    bool case_insensitive = false)
    {
        hs_database_t *db = nullptr;
        hs_compile_error_t *compile_err = nullptr;
        const unsigned hs_flags = static_cast<unsigned>(HS_MODE_BLOCK)
            | (case_insensitive ? static_cast<unsigned>(HS_FLAG_CASELESS) : 0u);
        if (hs_compile_lit(reinterpret_cast<const char *>(needle.data()),
                           0,
                           needle_len,
                           hs_flags,
                           nullptr,
                           &db,
                           &compile_err)
            != HS_SUCCESS)
        {
            hs_free_compile_error(compile_err);
            std::abort();
        }
        return db;
    }

    void bench_run_vectorscan(benchmark::State &state,
                              bench_data_kind kind,
                              size_t data_len,
                              size_t needle_len,
                              bool place_at_end,
                              size_t view_offset = 0,
                              bool case_insensitive = false)
    {
        const bench_dataset set = bench_make_dataset(
            kind, data_len, needle_len, place_at_end, case_insensitive);
        hs_database_t *db =
            bench_compile_hs(set.needle, set.needle_len, case_insensitive);
        hs_scratch_t *scratch = nullptr;
        if (hs_alloc_scratch(db, &scratch) != HS_SUCCESS)
            std::abort();

        size_t db_bytes = 0;
        size_t scratch_bytes = 0;
        if (hs_database_size(db, &db_bytes) != HS_SUCCESS
            || hs_scratch_size(scratch, &scratch_bytes) != HS_SUCCESS)
            std::abort();

        const char *view =
            reinterpret_cast<const char *>(set.data.data()) + view_offset;
        const unsigned int view_len =
            static_cast<unsigned int>(data_len - view_offset);

        size_t reported = 0;
        if (hs_scan(db,
                    view,
                    view_len,
                    0,
                    scratch,
                    bench_hs_record_event,
                    &reported)
            != HS_SUCCESS)
            std::abort();
        if (reported != set.hits)
            std::abort();

        state.counters["db_bytes"] =
            benchmark::Counter(static_cast<double>(db_bytes));
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] =
            benchmark::Counter(static_cast<double>(scratch_bytes));

        for (auto &&_ : state)
        {
            size_t hits = 0;
            hs_scan(
                db, view, view_len, 0, scratch, bench_hs_record_event, &hits);
            benchmark::DoNotOptimize(hits);
        }

        hs_free_scratch(scratch);
        hs_free_database(db);
        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(view_len));
    }

    void bench_run_compile_vectorscan(benchmark::State &state,
                                      bool case_insensitive)
    {
        const size_t needle_len = static_cast<size_t>(state.range(0));
        std::vector<uint8_t> needle =
            bench_make_bytes(needle_len + 1, bench_needle_seed);
        needle[needle_len] = 0;
        const unsigned hs_flags = static_cast<unsigned>(HS_MODE_BLOCK)
            | (case_insensitive ? static_cast<unsigned>(HS_FLAG_CASELESS) : 0u);

        for (auto &&_ : state)
        {
            hs_database_t *db = nullptr;
            hs_compile_error_t *compile_err = nullptr;
            if (hs_compile_lit(reinterpret_cast<const char *>(needle.data()),
                               0,
                               needle_len,
                               hs_flags,
                               nullptr,
                               &db,
                               &compile_err)
                != HS_SUCCESS)
            {
                hs_free_compile_error(compile_err);
                std::abort();
            }
            hs_free_database(db);
        }

        state.SetItemsProcessed(static_cast<int64_t>(state.iterations()));
    }
#endif

#ifdef MATCHA_HAVE_STRINGZILLA
    size_t bench_count_matches_sz(const char *view,
                                  size_t view_len,
                                  const char *needle,
                                  size_t needle_len)
    {
        size_t count = 0;
        const char *cur = view;
        size_t remaining = view_len;
        while (remaining >= needle_len)
        {
            const char *hit = sz_find(cur, remaining, needle, needle_len);
            if (hit == nullptr)
                break;
            count++;
            const size_t advance = static_cast<size_t>(hit - cur) + 1;
            cur += advance;
            remaining -= advance;
        }
        return count;
    }

    void bench_run_stringzilla(benchmark::State &state,
                               bench_data_kind kind,
                               size_t data_len,
                               size_t needle_len,
                               bool place_at_end,
                               size_t view_offset = 0)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end, false);
        const char *view =
            reinterpret_cast<const char *>(set.data.data()) + view_offset;
        const char *needle = reinterpret_cast<const char *>(set.needle.data());
        const size_t view_len = data_len - view_offset;

        if (set.hits > 1)
        {
            if (bench_count_matches_sz(view, view_len, needle, set.needle_len)
                != set.hits)
                std::abort();
        }
        else
        {
            const char *hit = sz_find(view, view_len, needle, set.needle_len);
            bench_check_first_hit(set, hit != nullptr, hit, view, view_len);
        }

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            if (set.hits > 1)
            {
                benchmark::DoNotOptimize(bench_count_matches_sz(
                    view, view_len, needle, set.needle_len));
            }
            else
            {
                benchmark::DoNotOptimize(
                    sz_find(view, view_len, needle, set.needle_len));
            }
        }

        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(view_len));
    }

    size_t bench_count_matches_sz_uncased(
        const char *view,
        size_t view_len,
        const char *needle,
        size_t needle_len,
        sz_utf8_uncased_needle_metadata_t *needle_metadata)
    {
        size_t count = 0;
        const char *cur = view;
        size_t remaining = view_len;
        sz_size_t matched_length = 0;
        while (remaining >= needle_len)
        {
            const char *hit = sz_utf8_uncased_search(cur,
                                                     remaining,
                                                     needle,
                                                     needle_len,
                                                     needle_metadata,
                                                     &matched_length);
            if (hit == nullptr)
                break;
            count++;
            const size_t advance = static_cast<size_t>(hit - cur) + 1;
            cur += advance;
            remaining -= advance;
        }
        return count;
    }

    void bench_run_sz_uncased(benchmark::State &state,
                              bench_data_kind kind,
                              size_t data_len,
                              size_t needle_len,
                              bool place_at_end,
                              size_t view_offset = 0)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end, true);
        const char *view =
            reinterpret_cast<const char *>(set.data.data()) + view_offset;
        const char *needle = reinterpret_cast<const char *>(set.needle.data());
        const size_t view_len = data_len - view_offset;

        /* zero-initialized metadata means "unknown": the backend analyzes the
         * needle on the first call and caches the result there */
        sz_utf8_uncased_needle_metadata_t needle_metadata{};
        sz_size_t matched_length = 0;
        const auto search = [&]() -> const char * {
            return sz_utf8_uncased_search(view,
                                          view_len,
                                          needle,
                                          set.needle_len,
                                          &needle_metadata,
                                          &matched_length);
        };

        if (set.hits > 1)
        {
            if (bench_count_matches_sz_uncased(
                    view, view_len, needle, set.needle_len, &needle_metadata)
                != set.hits)
                std::abort();
        }
        else
        {
            const char *hit = search();
            bench_check_first_hit(set, hit != nullptr, hit, view, view_len);
        }

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            if (set.hits > 1)
            {
                benchmark::DoNotOptimize(bench_count_matches_sz_uncased(
                    view, view_len, needle, set.needle_len, &needle_metadata));
            }
            else
            {
                benchmark::DoNotOptimize(search());
            }
        }

        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(view_len));
    }
#endif

    constexpr size_t bench_chunk_calls = 64u;

    bench_dataset bench_make_chunk_dataset(size_t chunk_len,
                                           bool case_insensitive)
    {
        return bench_make_dataset(bench_data_kind::random,
                                  chunk_len,
                                  bench_default_needle_len,
                                  false,
                                  case_insensitive);
    }

    void bench_run_chunk_matcha(benchmark::State &state,
                                size_t chunk_len,
                                bool case_insensitive = false)
    {
        const bench_dataset set =
            bench_make_chunk_dataset(chunk_len, case_insensitive);
        matcha_spm_db_t *db =
            bench_compile_db(set.needle, set.needle_len, case_insensitive);

        size_t db_bytes = 0;
        size_t compile_peak_bytes = 0;
        if (!bench_measure_db_memory(set.needle,
                                     set.needle_len,
                                     case_insensitive,
                                     &db_bytes,
                                     &compile_peak_bytes))
            std::abort();

        size_t reported = 0;
        if (matcha_scan(
                db, chunk_len, set.data.data(), bench_record_event, &reported)
                != MATCHA_SUCCESS
            || reported != set.hits)
            std::abort();

        state.counters["db_bytes"] =
            benchmark::Counter(static_cast<double>(db_bytes));
        state.counters["compile_peak_bytes"] =
            benchmark::Counter(static_cast<double>(compile_peak_bytes));
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            size_t hits = 0;
            for (size_t i = 0; i < bench_chunk_calls; i++)
                matcha_scan(
                    db, chunk_len, set.data.data(), bench_record_event, &hits);
            benchmark::DoNotOptimize(hits);
        }

        matcha_spm_db_destroy(db);
        state.SetItemsProcessed(static_cast<int64_t>(bench_chunk_calls)
                                * static_cast<int64_t>(state.iterations()));
    }

    void bench_run_chunk_libc(benchmark::State &state,
                              size_t chunk_len,
                              bool case_insensitive,
                              bench_libc_find_fn find)
    {
        const bench_dataset set =
            bench_make_chunk_dataset(chunk_len, case_insensitive);
        const char *haystack = reinterpret_cast<const char *>(set.data.data());
        const char *needle = reinterpret_cast<const char *>(set.needle.data());

        const char *first = find(haystack, needle);
        bench_check_first_hit(
            set, first != nullptr, first, haystack, chunk_len);

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            const char *hit = nullptr;
            for (size_t i = 0; i < bench_chunk_calls; i++)
                hit = find(haystack, needle);
            benchmark::DoNotOptimize(hit);
        }

        state.SetItemsProcessed(static_cast<int64_t>(bench_chunk_calls)
                                * static_cast<int64_t>(state.iterations()));
    }

    void bench_run_chunk_strstr(benchmark::State &state, size_t chunk_len)
    {
        bench_run_chunk_libc(state, chunk_len, false, std::strstr);
    }

#if defined(__GLIBC__)
    void bench_run_chunk_strcasestr(benchmark::State &state, size_t chunk_len)
    {
        bench_run_chunk_libc(state, chunk_len, true, strcasestr);
    }
#endif
#ifdef MATCHA_HAVE_VECTORSCAN
    void bench_run_chunk_vectorscan(benchmark::State &state,
                                    size_t chunk_len,
                                    bool case_insensitive = false)
    {
        const bench_dataset set =
            bench_make_chunk_dataset(chunk_len, case_insensitive);
        hs_database_t *db =
            bench_compile_hs(set.needle, set.needle_len, case_insensitive);
        hs_scratch_t *scratch = nullptr;
        if (hs_alloc_scratch(db, &scratch) != HS_SUCCESS)
            std::abort();

        size_t db_bytes = 0;
        size_t scratch_bytes = 0;
        if (hs_database_size(db, &db_bytes) != HS_SUCCESS
            || hs_scratch_size(scratch, &scratch_bytes) != HS_SUCCESS)
            std::abort();

        size_t reported = 0;
        if (hs_scan(db,
                    reinterpret_cast<const char *>(set.data.data()),
                    static_cast<unsigned int>(chunk_len),
                    0,
                    scratch,
                    bench_hs_record_event,
                    &reported)
                != HS_SUCCESS
            || reported != set.hits)
            std::abort();

        state.counters["db_bytes"] =
            benchmark::Counter(static_cast<double>(db_bytes));
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] =
            benchmark::Counter(static_cast<double>(scratch_bytes));

        for (auto &&_ : state)
        {
            size_t hits = 0;
            for (size_t i = 0; i < bench_chunk_calls; i++)
                hs_scan(db,
                        reinterpret_cast<const char *>(set.data.data()),
                        static_cast<unsigned int>(chunk_len),
                        0,
                        scratch,
                        bench_hs_record_event,
                        &hits);
            benchmark::DoNotOptimize(hits);
        }

        hs_free_scratch(scratch);
        hs_free_database(db);
        state.SetItemsProcessed(static_cast<int64_t>(bench_chunk_calls)
                                * static_cast<int64_t>(state.iterations()));
    }
#endif

#ifdef MATCHA_HAVE_STRINGZILLA
    void bench_run_chunk_stringzilla(benchmark::State &state, size_t chunk_len)
    {
        const bench_dataset set = bench_make_chunk_dataset(chunk_len, false);
        const char *haystack = reinterpret_cast<const char *>(set.data.data());
        const char *needle = reinterpret_cast<const char *>(set.needle.data());

        const char *first =
            sz_find(haystack, chunk_len, needle, set.needle_len);
        bench_check_first_hit(
            set, first != nullptr, first, haystack, chunk_len);

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            const char *hit = nullptr;
            for (size_t i = 0; i < bench_chunk_calls; i++)
                hit = sz_find(haystack, chunk_len, needle, set.needle_len);
            benchmark::DoNotOptimize(hit);
        }

        state.SetItemsProcessed(static_cast<int64_t>(bench_chunk_calls)
                                * static_cast<int64_t>(state.iterations()));
    }

    void bench_run_chunk_sz_uncased(benchmark::State &state, size_t chunk_len)
    {
        const bench_dataset set = bench_make_chunk_dataset(chunk_len, true);
        const char *haystack = reinterpret_cast<const char *>(set.data.data());
        const char *needle = reinterpret_cast<const char *>(set.needle.data());

        /* zero-initialized metadata means "unknown": the backend analyzes the
         * needle on the first call and caches the result there */
        sz_utf8_uncased_needle_metadata_t needle_metadata{};
        sz_size_t matched_length = 0;
        const auto search = [&]() -> const char * {
            return sz_utf8_uncased_search(haystack,
                                          chunk_len,
                                          needle,
                                          set.needle_len,
                                          &needle_metadata,
                                          &matched_length);
        };

        const char *first = search();
        bench_check_first_hit(
            set, first != nullptr, first, haystack, chunk_len);

        state.counters["db_bytes"] = benchmark::Counter(0.0);
        state.counters["compile_peak_bytes"] = benchmark::Counter(0.0);
        state.counters["scratch_bytes"] = benchmark::Counter(0.0);

        for (auto &&_ : state)
        {
            const char *hit = nullptr;
            for (size_t i = 0; i < bench_chunk_calls; i++)
                hit = search();
            benchmark::DoNotOptimize(hit);
        }

        state.SetItemsProcessed(static_cast<int64_t>(bench_chunk_calls)
                                * static_cast<int64_t>(state.iterations()));
    }
#endif

    /* Case-insensitive variants of every classic family: same datasets,
     * args and generators as the classic path, only the needle is compiled
     * with MATCHA_SPM_CASE_INSENSITIVE. Registered programmatically so the
     * classic registrations above stay untouched. */
    void register_case_insensitive_benchmarks()
    {
        benchmark::RegisterBenchmark(
            "matcha_scan/ci_miss",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::random,
                                 static_cast<size_t>(state.range(0)),
                                 bench_default_needle_len,
                                 false,
                                 0,
                                 true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_find",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::random,
                                 static_cast<size_t>(state.range(0)),
                                 bench_default_needle_len,
                                 true,
                                 0,
                                 true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_miss",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::random,
                                 bench_default_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 false,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_find",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::random,
                                 bench_default_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 true,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_hostile_miss",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::hostile,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 false,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_hostile_find",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::hostile,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 true,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_dense_miss",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::dense,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 false,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_dense_find",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::dense,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 true,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_flood",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::flood,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 true,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 4 })
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_many_hits",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::many_hits,
                                 bench_offensive_data_len,
                                 static_cast<size_t>(state.range(0)),
                                 false,
                                 0,
                                 true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_unaligned",
            [](benchmark::State &state) {
                bench_run_matcha(state,
                                 bench_data_kind::random,
                                 bench_default_data_len,
                                 bench_default_needle_len,
                                 true,
                                 static_cast<size_t>(state.range(0)),
                                 true);
            })
            ->ArgName("offset")
            ->Args({ 1 })
            ->Args({ 7 })
            ->Args({ 15 });

        benchmark::RegisterBenchmark(
            "matcha_scan/ci_chunk",
            [](benchmark::State &state) {
                bench_run_chunk_matcha(
                    state, static_cast<size_t>(state.range(0)), true);
            })
            ->ArgName("chunk_len")
            ->Args({ 64 })
            ->Args({ 256 });

#if defined(MATCHA_HAVE_VECTORSCAN)
        benchmark::RegisterBenchmark(
            "vectorscan/ci_miss",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     false,
                                     0,
                                     true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_find",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     true,
                                     0,
                                     true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_miss",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_find",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_hostile_miss",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_hostile_find",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_dense_miss",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_dense_find",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_flood",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::flood,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 4 })
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_many_hits",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::many_hits,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false,
                                     0,
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_unaligned",
            [](benchmark::State &state) {
                bench_run_vectorscan(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     bench_default_needle_len,
                                     true,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("offset")
            ->Args({ 1 })
            ->Args({ 7 })
            ->Args({ 15 });

        benchmark::RegisterBenchmark(
            "vectorscan/ci_chunk",
            [](benchmark::State &state) {
                bench_run_chunk_vectorscan(
                    state, static_cast<size_t>(state.range(0)), true);
            })
            ->ArgName("chunk_len")
            ->Args({ 64 })
            ->Args({ 256 });
#endif

#if defined(MATCHA_HAVE_STRINGZILLA)
        benchmark::RegisterBenchmark(
            "stringzilla/ci_miss",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     false);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_find",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_miss",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_find",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_hostile_miss",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_hostile_find",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_dense_miss",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_dense_find",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_flood",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::flood,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 4 })
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_many_hits",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::many_hits,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_unaligned",
            [](benchmark::State &state) {
                bench_run_sz_uncased(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     bench_default_needle_len,
                                     true,
                                     static_cast<size_t>(state.range(0)));
            })
            ->ArgName("offset")
            ->Args({ 1 })
            ->Args({ 7 })
            ->Args({ 15 });

        benchmark::RegisterBenchmark(
            "stringzilla/ci_chunk",
            [](benchmark::State &state) {
                bench_run_chunk_sz_uncased(state,
                                           static_cast<size_t>(state.range(0)));
            })
            ->ArgName("chunk_len")
            ->Args({ 64 })
            ->Args({ 256 });
#endif

#if defined(__GLIBC__)
        benchmark::RegisterBenchmark(
            "strcasestr/ci_miss",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     false);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_find",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::random,
                                     static_cast<size_t>(state.range(0)),
                                     bench_default_needle_len,
                                     true);
            })
            ->ArgName("data_len")
            ->RangeMultiplier(4)
            ->Range(256, 1u << 20u)
            ->Args({ 100003 })
            ->Args({ 262145 })
            ->Args({ 524289 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_miss",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_find",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 1 })
            ->Args({ 2 })
            ->Args({ 4 })
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 32 })
            ->Args({ 64 })
            ->Args({ 3 })
            ->Args({ 5 })
            ->Args({ 7 })
            ->Args({ 12 })
            ->Args({ 15 })
            ->Args({ 17 })
            ->Args({ 20 })
            ->Args({ 33 })
            ->Args({ 48 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_hostile_miss",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_hostile_find",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::hostile,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 8 })
            ->Args({ 16 })
            ->Args({ 33 })
            ->Args({ 64 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_dense_miss",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_dense_find",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::dense,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_flood",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::flood,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     true);
            })
            ->ArgName("needle_len")
            ->Args({ 4 })
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_many_hits",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::many_hits,
                                     bench_offensive_data_len,
                                     static_cast<size_t>(state.range(0)),
                                     false);
            })
            ->ArgName("needle_len")
            ->Args({ 16 })
            ->Args({ 33 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_unaligned",
            [](benchmark::State &state) {
                bench_run_strcasestr(state,
                                     bench_data_kind::random,
                                     bench_default_data_len,
                                     bench_default_needle_len,
                                     true,
                                     static_cast<size_t>(state.range(0)));
            })
            ->ArgName("offset")
            ->Args({ 1 })
            ->Args({ 7 })
            ->Args({ 15 });

        benchmark::RegisterBenchmark(
            "strcasestr/ci_chunk",
            [](benchmark::State &state) {
                bench_run_chunk_strcasestr(state,
                                           static_cast<size_t>(state.range(0)));
            })
            ->ArgName("chunk_len")
            ->Args({ 64 })
            ->Args({ 256 });
#endif
    }
} // namespace

#ifdef MATCHA_HAVE_STRINGZILLA
void BM_stringzilla_miss_size(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::random,
                          static_cast<size_t>(state.range(0)),
                          bench_default_needle_len,
                          false);
}

void BM_stringzilla_find_size(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::random,
                          static_cast<size_t>(state.range(0)),
                          bench_default_needle_len,
                          true);
}

void BM_stringzilla_miss_needle(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::random,
                          bench_default_data_len,
                          static_cast<size_t>(state.range(0)),
                          false);
}

void BM_stringzilla_find_needle(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::random,
                          bench_default_data_len,
                          static_cast<size_t>(state.range(0)),
                          true);
}

void BM_stringzilla_offensive(benchmark::State &state,
                              bench_data_kind kind,
                              bool place_at_end)
{
    bench_run_stringzilla(state,
                          kind,
                          bench_offensive_data_len,
                          static_cast<size_t>(state.range(0)),
                          place_at_end);
}

BENCHMARK(BM_stringzilla_miss_size)
    ->Name("stringzilla/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_stringzilla_find_size)
    ->Name("stringzilla/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_stringzilla_miss_needle)
    ->Name("stringzilla/miss")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_stringzilla_find_needle)
    ->Name("stringzilla/find")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK_CAPTURE(BM_stringzilla_offensive,
                  hostile_miss,
                  bench_data_kind::hostile,
                  false)
    ->Name("stringzilla/hostile_miss")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_stringzilla_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("stringzilla/hostile_find")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_stringzilla_offensive,
                  dense_miss,
                  bench_data_kind::dense,
                  false)
    ->Name("stringzilla/dense_miss")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK_CAPTURE(BM_stringzilla_offensive,
                  dense_find,
                  bench_data_kind::dense,
                  true)
    ->Name("stringzilla/dense_find")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

void BM_stringzilla_flood(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::flood,
                          bench_offensive_data_len,
                          static_cast<size_t>(state.range(0)),
                          true);
}

void BM_stringzilla_many_hits(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::many_hits,
                          bench_offensive_data_len,
                          static_cast<size_t>(state.range(0)),
                          false);
}

void BM_stringzilla_unaligned(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_data_kind::random,
                          bench_default_data_len,
                          bench_default_needle_len,
                          true,
                          static_cast<size_t>(state.range(0)));
}

void BM_stringzilla_chunk(benchmark::State &state)
{
    bench_run_chunk_stringzilla(state, static_cast<size_t>(state.range(0)));
}

BENCHMARK(BM_stringzilla_flood)
    ->Name("stringzilla/flood")
    ->ArgName("needle_len")
    ->Args({ 4 })
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_stringzilla_many_hits)
    ->Name("stringzilla/many_hits")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_stringzilla_unaligned)
    ->Name("stringzilla/unaligned")
    ->ArgName("offset")
    ->Args({ 1 })
    ->Args({ 7 })
    ->Args({ 15 });

BENCHMARK(BM_stringzilla_chunk)
    ->Name("stringzilla/chunk")
    ->ArgName("chunk_len")
    ->Args({ 64 })
    ->Args({ 256 });
#endif

#ifdef MATCHA_HAVE_VECTORSCAN
void BM_vectorscan_miss_size(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::random,
                         static_cast<size_t>(state.range(0)),
                         bench_default_needle_len,
                         false);
}

void BM_vectorscan_find_size(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::random,
                         static_cast<size_t>(state.range(0)),
                         bench_default_needle_len,
                         true);
}

void BM_vectorscan_miss_needle(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::random,
                         bench_default_data_len,
                         static_cast<size_t>(state.range(0)),
                         false);
}

void BM_vectorscan_find_needle(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::random,
                         bench_default_data_len,
                         static_cast<size_t>(state.range(0)),
                         true);
}

void BM_vectorscan_offensive(benchmark::State &state,
                             bench_data_kind kind,
                             bool place_at_end)
{
    bench_run_vectorscan(state,
                         kind,
                         bench_offensive_data_len,
                         static_cast<size_t>(state.range(0)),
                         place_at_end);
}

BENCHMARK(BM_vectorscan_miss_size)
    ->Name("vectorscan/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_vectorscan_find_size)
    ->Name("vectorscan/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_vectorscan_miss_needle)
    ->Name("vectorscan/miss")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_vectorscan_find_needle)
    ->Name("vectorscan/find")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK_CAPTURE(BM_vectorscan_offensive,
                  hostile_miss,
                  bench_data_kind::hostile,
                  false)
    ->Name("vectorscan/hostile_miss")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_vectorscan_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("vectorscan/hostile_find")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_vectorscan_offensive,
                  dense_miss,
                  bench_data_kind::dense,
                  false)
    ->Name("vectorscan/dense_miss")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK_CAPTURE(BM_vectorscan_offensive,
                  dense_find,
                  bench_data_kind::dense,
                  true)
    ->Name("vectorscan/dense_find")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

void BM_vectorscan_flood(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::flood,
                         bench_offensive_data_len,
                         static_cast<size_t>(state.range(0)),
                         true);
}

void BM_vectorscan_many_hits(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::many_hits,
                         bench_offensive_data_len,
                         static_cast<size_t>(state.range(0)),
                         false);
}

void BM_vectorscan_unaligned(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_data_kind::random,
                         bench_default_data_len,
                         bench_default_needle_len,
                         true,
                         static_cast<size_t>(state.range(0)));
}

void BM_vectorscan_chunk(benchmark::State &state)
{
    bench_run_chunk_vectorscan(state, static_cast<size_t>(state.range(0)));
}

BENCHMARK(BM_vectorscan_flood)
    ->Name("vectorscan/flood")
    ->ArgName("needle_len")
    ->Args({ 4 })
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_vectorscan_many_hits)
    ->Name("vectorscan/many_hits")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_vectorscan_unaligned)
    ->Name("vectorscan/unaligned")
    ->ArgName("offset")
    ->Args({ 1 })
    ->Args({ 7 })
    ->Args({ 15 });

BENCHMARK(BM_vectorscan_chunk)
    ->Name("vectorscan/chunk")
    ->ArgName("chunk_len")
    ->Args({ 64 })
    ->Args({ 256 });

void BM_vectorscan_compile(benchmark::State &state, bool case_insensitive)
{
    bench_run_compile_vectorscan(state, case_insensitive);
}

BENCHMARK_CAPTURE(BM_vectorscan_compile, sens, false)
    ->Name("vectorscan/compile")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK_CAPTURE(BM_vectorscan_compile, insens, true)
    ->Name("vectorscan/ci_compile")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });
#endif

void BM_matcha_scan_miss_size(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::random,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     false);
}

void BM_matcha_scan_find_size(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::random,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     true);
}

void BM_strstr_miss_size(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::random,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     false);
}

void BM_strstr_find_size(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::random,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     true);
}

void BM_matcha_scan_miss_needle(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_matcha_scan_find_needle(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

void BM_strstr_miss_needle(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_strstr_find_needle(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

void BM_matcha_offensive(benchmark::State &state,
                         bench_data_kind kind,
                         bool place_at_end)
{
    bench_run_matcha(state,
                     kind,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     place_at_end);
}

void BM_strstr_offensive(benchmark::State &state,
                         bench_data_kind kind,
                         bool place_at_end)
{
    bench_run_strstr(state,
                     kind,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     place_at_end);
}

BENCHMARK(BM_matcha_scan_miss_size)
    ->Name("matcha_scan/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_matcha_scan_find_size)
    ->Name("matcha_scan/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_strstr_miss_size)
    ->Name("strstr/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_strstr_find_size)
    ->Name("strstr/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u)
    ->Args({ 100003 })
    ->Args({ 262145 })
    ->Args({ 524289 });

BENCHMARK(BM_matcha_scan_miss_needle)
    ->Name("matcha_scan/miss")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_matcha_scan_find_needle)
    ->Name("matcha_scan/find")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_strstr_miss_needle)
    ->Name("strstr/miss")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_strstr_find_needle)
    ->Name("strstr/find")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK_CAPTURE(BM_matcha_offensive,
                  hostile_miss,
                  bench_data_kind::hostile,
                  false)
    ->Name("matcha_scan/hostile_miss")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_matcha_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("matcha_scan/hostile_find")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_matcha_offensive,
                  dense_miss,
                  bench_data_kind::dense,
                  false)
    ->Name("matcha_scan/dense_miss")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK_CAPTURE(BM_matcha_offensive, dense_find, bench_data_kind::dense, true)
    ->Name("matcha_scan/dense_find")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK_CAPTURE(BM_strstr_offensive,
                  hostile_miss,
                  bench_data_kind::hostile,
                  false)
    ->Name("strstr/hostile_miss")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_strstr_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("strstr/hostile_find")
    ->ArgName("needle_len")
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_strstr_offensive,
                  dense_miss,
                  bench_data_kind::dense,
                  false)
    ->Name("strstr/dense_miss")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK_CAPTURE(BM_strstr_offensive, dense_find, bench_data_kind::dense, true)
    ->Name("strstr/dense_find")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

void BM_matcha_scan_flood(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::flood,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

void BM_matcha_scan_many_hits(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::many_hits,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_matcha_scan_unaligned(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     bench_default_needle_len,
                     true,
                     static_cast<size_t>(state.range(0)));
}

void BM_matcha_scan_chunk(benchmark::State &state)
{
    bench_run_chunk_matcha(state, static_cast<size_t>(state.range(0)));
}

void BM_strstr_flood(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::flood,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

void BM_strstr_many_hits(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::many_hits,
                     bench_offensive_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_strstr_unaligned(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_data_kind::random,
                     bench_default_data_len,
                     bench_default_needle_len,
                     true,
                     static_cast<size_t>(state.range(0)));
}

void BM_strstr_chunk(benchmark::State &state)
{
    bench_run_chunk_strstr(state, static_cast<size_t>(state.range(0)));
}

BENCHMARK(BM_matcha_scan_flood)
    ->Name("matcha_scan/flood")
    ->ArgName("needle_len")
    ->Args({ 4 })
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_matcha_scan_many_hits)
    ->Name("matcha_scan/many_hits")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_matcha_scan_unaligned)
    ->Name("matcha_scan/unaligned")
    ->ArgName("offset")
    ->Args({ 1 })
    ->Args({ 7 })
    ->Args({ 15 });

BENCHMARK(BM_matcha_scan_chunk)
    ->Name("matcha_scan/chunk")
    ->ArgName("chunk_len")
    ->Args({ 64 })
    ->Args({ 256 });

void BM_matcha_compile(benchmark::State &state, bool case_insensitive)
{
    bench_run_compile_matcha(state, case_insensitive);
}

BENCHMARK_CAPTURE(BM_matcha_compile, sens, false)
    ->Name("matcha_scan/compile")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK_CAPTURE(BM_matcha_compile, insens, true)
    ->Name("matcha_scan/ci_compile")
    ->ArgName("needle_len")
    ->Args({ 1 })
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 })
    ->Args({ 3 })
    ->Args({ 5 })
    ->Args({ 7 })
    ->Args({ 12 })
    ->Args({ 15 })
    ->Args({ 17 })
    ->Args({ 20 })
    ->Args({ 33 })
    ->Args({ 48 });

BENCHMARK(BM_strstr_flood)
    ->Name("strstr/flood")
    ->ArgName("needle_len")
    ->Args({ 4 })
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_strstr_many_hits)
    ->Name("strstr/many_hits")
    ->ArgName("needle_len")
    ->Args({ 16 })
    ->Args({ 33 });

BENCHMARK(BM_strstr_unaligned)
    ->Name("strstr/unaligned")
    ->ArgName("offset")
    ->Args({ 1 })
    ->Args({ 7 })
    ->Args({ 15 });

BENCHMARK(BM_strstr_chunk)
    ->Name("strstr/chunk")
    ->ArgName("chunk_len")
    ->Args({ 64 })
    ->Args({ 256 });

int main(int argc, char **argv)
{
    if (matcha_init() != MATCHA_SUCCESS)
        return 1;
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv))
        return 1;
    register_case_insensitive_benchmarks();
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
