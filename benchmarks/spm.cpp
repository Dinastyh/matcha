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

    bench_dataset
    bench_make_dataset(size_t data_len, size_t needle_len, bool place_at_end)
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
            {
                std::copy_n(
                    set.needle.begin(),
                    needle_len,
                    set.data.begin()
                        + static_cast<std::ptrdiff_t>(data_len - needle_len));
            }
            set.hits =
                bench_count_hits(set.data, data_len, set.needle, needle_len);
            if (set.hits == expected_hits)
                return set;
        }
        std::abort();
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
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(data_len, needle_len, place_at_end);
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
                          size_t data_len,
                          size_t needle_len,
                          bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(data_len, needle_len, place_at_end);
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
                              size_t data_len,
                              size_t needle_len,
                              bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(data_len, needle_len, place_at_end);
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
                               size_t data_len,
                               size_t needle_len,
                               bool place_at_end)
    {
        const bench_dataset set =
            bench_make_dataset(data_len, needle_len, place_at_end);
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
                          static_cast<size_t>(state.range(0)),
                          bench_default_needle_len,
                          false);
}

void BM_stringzilla_find_size(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          static_cast<size_t>(state.range(0)),
                          bench_default_needle_len,
                          true);
}

void BM_stringzilla_miss_needle(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_default_data_len,
                          static_cast<size_t>(state.range(0)),
                          false);
}

void BM_stringzilla_find_needle(benchmark::State &state)
{
    bench_run_stringzilla(state,
                          bench_default_data_len,
                          static_cast<size_t>(state.range(0)),
                          true);
}

BENCHMARK(BM_stringzilla_miss_size)
    ->Name("stringzilla/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_stringzilla_find_size)
    ->Name("stringzilla/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_stringzilla_miss_needle)
    ->Name("stringzilla/miss")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

BENCHMARK(BM_stringzilla_find_needle)
    ->Name("stringzilla/find")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });
#endif

#ifdef MATCHA_HAVE_VECTORSCAN
void BM_vectorscan_miss_size(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         static_cast<size_t>(state.range(0)),
                         bench_default_needle_len,
                         false);
}

void BM_vectorscan_find_size(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         static_cast<size_t>(state.range(0)),
                         bench_default_needle_len,
                         true);
}

void BM_vectorscan_miss_needle(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_default_data_len,
                         static_cast<size_t>(state.range(0)),
                         false);
}

void BM_vectorscan_find_needle(benchmark::State &state)
{
    bench_run_vectorscan(state,
                         bench_default_data_len,
                         static_cast<size_t>(state.range(0)),
                         true);
}

BENCHMARK(BM_vectorscan_miss_size)
    ->Name("vectorscan/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_vectorscan_find_size)
    ->Name("vectorscan/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_vectorscan_miss_needle)
    ->Name("vectorscan/miss")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

BENCHMARK(BM_vectorscan_find_needle)
    ->Name("vectorscan/find")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });
#endif

void BM_matcha_scan_miss_size(benchmark::State &state)
{
    bench_run_matcha(state,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     false);
}

void BM_matcha_scan_find_size(benchmark::State &state)
{
    bench_run_matcha(state,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     true);
}

void BM_strstr_miss_size(benchmark::State &state)
{
    bench_run_strstr(state,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     false);
}

void BM_strstr_find_size(benchmark::State &state)
{
    bench_run_strstr(state,
                     static_cast<size_t>(state.range(0)),
                     bench_default_needle_len,
                     true);
}

void BM_matcha_scan_miss_needle(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_matcha_scan_find_needle(benchmark::State &state)
{
    bench_run_matcha(state,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

void BM_strstr_miss_needle(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     false);
}

void BM_strstr_find_needle(benchmark::State &state)
{
    bench_run_strstr(state,
                     bench_default_data_len,
                     static_cast<size_t>(state.range(0)),
                     true);
}

BENCHMARK(BM_matcha_scan_miss_size)
    ->Name("matcha_scan/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_matcha_scan_find_size)
    ->Name("matcha_scan/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_strstr_miss_size)
    ->Name("strstr/miss")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_strstr_find_size)
    ->Name("strstr/find")
    ->ArgName("data_len")
    ->RangeMultiplier(4)
    ->Range(256, 1u << 20u);

BENCHMARK(BM_matcha_scan_miss_needle)
    ->Name("matcha_scan/miss")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

BENCHMARK(BM_matcha_scan_find_needle)
    ->Name("matcha_scan/find")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

BENCHMARK(BM_strstr_miss_needle)
    ->Name("strstr/miss")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

BENCHMARK(BM_strstr_find_needle)
    ->Name("strstr/find")
    ->ArgName("needle_len")
    ->Args({ 2 })
    ->Args({ 4 })
    ->Args({ 8 })
    ->Args({ 16 })
    ->Args({ 32 })
    ->Args({ 64 });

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
