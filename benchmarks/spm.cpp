#include <algorithm>
#include <benchmark/benchmark.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "Matcha/matcha.h"

#ifdef MATCHA_HAVE_VECTORSCAN
#    include <hs.h>
#endif

#ifdef MATCHA_HAVE_STRINGZILLA
#    include <stringzilla/find.h>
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

    enum class bench_data_kind
    {
        random,
        hostile,
        dense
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
                            size_t needle_len)
    {
        const auto last = data.begin() + static_cast<std::ptrdiff_t>(data_len);
        const auto needle_last =
            needle.begin() + static_cast<std::ptrdiff_t>(needle_len);
        auto begin = data.begin();
        size_t hits = 0;
        while ((begin = std::search(begin, last, needle.begin(), needle_last))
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

    bench_dataset bench_make_random_dataset(size_t data_len,
                                            size_t needle_len,
                                            bool place_at_end)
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
            if (place_at_end)
                set = bench_place_needle_at_end(std::move(set));
            set.hits =
                bench_count_hits(set.data, data_len, set.needle, needle_len);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_hostile_dataset(size_t data_len,
                                             size_t needle_len,
                                             bool place_at_end)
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

            const size_t flip_index =
                1 + ((needle_len / 2 + attempt) % (needle_len - 2));
            const uint8_t flip_byte = set.needle[flip_index];
            const uint8_t flip_value =
                static_cast<uint8_t>(flip_byte == 255u ? 1u : flip_byte + 1u);

            std::vector<uint8_t> bytes(data_len + 1);
            for (size_t i = 0; i < data_len; i++)
            {
                const size_t unit_index = i % needle_len;
                bytes[i] = unit_index == flip_index ? flip_value
                                                    : set.needle[unit_index];
            }
            bytes[data_len] = 0;
            set.data = std::move(bytes);
            if (place_at_end)
                set = bench_place_needle_at_end(std::move(set));
            set.hits =
                bench_count_hits(set.data, data_len, set.needle, needle_len);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_dense_dataset(size_t data_len,
                                           size_t needle_len,
                                           bool place_at_end)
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
            set.hits =
                bench_count_hits(set.data, data_len, set.needle, needle_len);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
    }

    bench_dataset bench_make_dataset(bench_data_kind kind,
                                     size_t data_len,
                                     size_t needle_len,
                                     bool place_at_end)
    {
        if (kind == bench_data_kind::hostile)
            return bench_make_hostile_dataset(
                data_len, needle_len, place_at_end);
        if (kind == bench_data_kind::dense)
            return bench_make_dense_dataset(data_len, needle_len, place_at_end);
        return bench_make_random_dataset(data_len, needle_len, place_at_end);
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
                                      size_t needle_len)
    {
        matcha_spm_db_t *db = matcha_spm_db_create();
        if (!db
            || matcha_compile(db,
                              needle_len,
                              needle.data(),
                              bench_needle_id,
                              MATCHA_SPM_NO_FLAGS)
                != MATCHA_SUCCESS)
            std::abort();
        return db;
    }

    void bench_run_matcha(benchmark::State &state,
                          bench_data_kind kind,
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end);
        matcha_spm_db_t *db = bench_compile_db(set.needle, set.needle_len);

        size_t reported = 0;
        if (matcha_scan(db,
                        set.data_len,
                        set.data.data(),
                        bench_record_event,
                        &reported)
            != MATCHA_SUCCESS)
            std::abort();
        if (reported != set.hits)
            std::abort();

        for (auto &&_ : state)
        {
            size_t hits = 0;
            matcha_scan(
                db, set.data_len, set.data.data(), bench_record_event, &hits);
            benchmark::DoNotOptimize(hits);
        }

        matcha_spm_db_destroy(db);
        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(data_len));
    }

    void bench_run_strstr(benchmark::State &state,
                          bench_data_kind kind,
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end);
        const char *haystack = reinterpret_cast<const char *>(set.data.data());
        const char *needle = reinterpret_cast<const char *>(set.needle.data());

        const char *hit = std::strstr(haystack, needle);
        if (place_at_end != (hit != nullptr))
            std::abort();
        if (hit != nullptr
            && hit
                != haystack
                    + static_cast<std::ptrdiff_t>(data_len - needle_len))
            std::abort();

        for (auto &&_ : state)
        {
            benchmark::DoNotOptimize(std::strstr(haystack, needle));
        }

        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(data_len));
    }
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
                                    size_t needle_len)
    {
        hs_database_t *db = nullptr;
        hs_compile_error_t *compile_err = nullptr;
        if (hs_compile_lit(reinterpret_cast<const char *>(needle.data()),
                           0,
                           needle_len,
                           HS_MODE_BLOCK,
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
                              bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end);
        hs_database_t *db = bench_compile_hs(set.needle, set.needle_len);
        hs_scratch_t *scratch = nullptr;
        if (hs_alloc_scratch(db, &scratch) != HS_SUCCESS)
            std::abort();

        size_t reported = 0;
        if (hs_scan(db,
                    reinterpret_cast<const char *>(set.data.data()),
                    static_cast<unsigned int>(set.data_len),
                    0,
                    scratch,
                    bench_hs_record_event,
                    &reported)
            != HS_SUCCESS)
            std::abort();
        if (reported != set.hits)
            std::abort();

        for (auto &&_ : state)
        {
            size_t hits = 0;
            hs_scan(db,
                    reinterpret_cast<const char *>(set.data.data()),
                    static_cast<unsigned int>(set.data_len),
                    0,
                    scratch,
                    bench_hs_record_event,
                    &hits);
            benchmark::DoNotOptimize(hits);
        }

        hs_free_scratch(scratch);
        hs_free_database(db);
        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(data_len));
    }
#endif

#ifdef MATCHA_HAVE_STRINGZILLA
    void bench_run_stringzilla(benchmark::State &state,
                               bench_data_kind kind,
                               size_t data_len,
                               size_t needle_len,
                               bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(kind, data_len, needle_len, place_at_end);
        const char *haystack = reinterpret_cast<const char *>(set.data.data());
        const char *needle = reinterpret_cast<const char *>(set.needle.data());

        const char *hit =
            sz_find(haystack, set.data_len, needle, set.needle_len);
        if (place_at_end != (hit != nullptr))
            std::abort();
        if (hit != nullptr
            && hit
                != haystack
                    + static_cast<std::ptrdiff_t>(data_len - needle_len))
            std::abort();

        for (auto &&_ : state)
        {
            benchmark::DoNotOptimize(
                sz_find(haystack, set.data_len, needle, set.needle_len));
        }

        state.SetBytesProcessed(static_cast<int64_t>(state.iterations())
                                * static_cast<int64_t>(data_len));
    }
#endif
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
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_stringzilla_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("stringzilla/hostile_find")
    ->ArgName("needle_len")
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
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_vectorscan_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("vectorscan/hostile_find")
    ->ArgName("needle_len")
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
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_matcha_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("matcha_scan/hostile_find")
    ->ArgName("needle_len")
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
    ->Args({ 16 })
    ->Args({ 33 })
    ->Args({ 64 });

BENCHMARK_CAPTURE(BM_strstr_offensive,
                  hostile_find,
                  bench_data_kind::hostile,
                  true)
    ->Name("strstr/hostile_find")
    ->ArgName("needle_len")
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

int main(int argc, char **argv)
{
    if (matcha_init() != MATCHA_SUCCESS)
        return 1;
    benchmark::Initialize(&argc, argv);
    if (benchmark::ReportUnrecognizedArguments(argc, argv))
        return 1;
    benchmark::RunSpecifiedBenchmarks();
    benchmark::Shutdown();
    return 0;
}
