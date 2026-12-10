# Matcha

Matcha is a small C library for high performance pattern matching. Its first module, **SPM**
(single pattern matching), finds byte strings (needles) inside a buffer and
reports every hit through a callback that you provide.

```c
#include "Matcha/matcha.h"

int on_event(uint32_t id, size_t from, size_t to, matcha_spm_flags_t flags, void *context)
{
    /* "from" is the offset of the first matched byte, "to" is one past the
     * last matched byte. Return non-zero here to stop the scan early. */
    return 0;
}

matcha_spm_db_t *db = matcha_spm_db_create();
matcha_init();
matcha_compile(db, 5, (const uint8_t *)"hello", 1, MATCHA_SPM_NO_FLAGS);
matcha_scan(db, buffer_len, buffer, on_event, NULL);
matcha_spm_db_destroy(db);
```

Pass `MATCHA_SPM_CASE_INSENSITIVE` instead of `MATCHA_SPM_NO_FLAGS` to
match ASCII letters case-insensitively (digits and symbols still compare
exactly). The database holds a single pattern: calling `matcha_compile()`
again replaces the needle. All functions that can fail return a
`matcha_error_t` (`0` is success, errors are negative), so check them in
real code.

## What you need

| Tool | Needed for | Check with |
|---|---|---|
| GCC or Clang | everything | `cc --version` |
| Meson 1.3+ | everything | `meson --version` |
| Ninja | everything | `ninja --version` |
| Criterion | unit tests | `pkg-config --modversion criterion` |
| Google Benchmark | benchmarks | `pkg-config --modversion benchmark` |
| CMake, Ragel, Boost headers | VectorScan in the benchmark | `cmake --version`, `ragel --version` |
| uv (Python) | benchmark driver | `uv --version` |

Everything is optional except the compiler, Meson and Ninja. The library
itself only needs the C standard library.

On Arch Linux, everything is already aviable on pacman:

```sh
sudo pacman -S --needed boost ragel cmake criterion benchmark uv
```

## How to compile

```sh
meson setup build
ninja -C build
```

The first command reads the project and prepares the `build` folder. The
second command compiles everything. The project builds with `-O2` by
default (debug info and sanitizers are off, see the options below).

To install the library and headers on your system:

```sh
sudo meson install -C build
```

### Build options

You can change options when you run `meson setup`, or later with
`meson configure build -Doption=value`.

| Option | Values | What it does |
|---|---|---|
| `param_checks` | `true` / `false` | Check function arguments (NULL pointers, empty needles). `false` removes those checks for more speed, but wrong arguments then cause undefined behavior. |
| `dispatch` | `runtime` / `ifunc` / `static` | How `matcha_scan()` picks the SIMD code: `runtime` picks the best one for your CPU when the program starts (default), `ifunc` lets the system loader pick it, `static` always calls one fixed implementation. |
| `dispatch_isa` | `base` / `sse2` / `avx2` / `avx512f` / `neon` | Only used with `dispatch=static`: which implementation to call. |
| `sanitizers` | `none` / `undefined` / `address` / `memory` / `address,undefined` / `memory,undefined` | Build the library and tests with sanitizers for testing. An active build also compiles with `-g` and frame pointers. See "Testing with sanitizers" below. |
| `benchmarks` | `auto` / `enabled` / `disabled` | Build the benchmark. `auto` (default) builds it when Google Benchmark is found. |

Example: a build without argument checks, fixed to AVX2:

```sh
meson setup build-avx2 -Dparam_checks=false -Ddispatch=static -Ddispatch_isa=avx2
```

## How to test

```sh
meson test -C build
```

This runs two tests:

1. **c11-public-api** — always runs. It checks that the public headers can be
   used from a plain C11 program.
2. **Unitary Tests** — runs only if Criterion is installed. These are the
   detailed unit tests for SPM. In a memory-sanitizer build this suite is
   skipped, see below.

If a test fails, see why with:

```sh
meson test -C build --print-errorlogs
```

### Testing with sanitizers

The library and its tests can be built with sanitizers: UBSan (`undefined`),
ASan (`address`) and MSan (`memory`), alone or in the combinations shown in
the options table. A sanitized build compiles with `-fsanitize=...`, `-g`
and `-fno-omit-frame-pointer`.

Sanitizer settings are fixed when you run `meson setup`, so use a dedicated
build folder for them:

```sh
CC=clang meson setup build-san -Dsanitizers=memory,undefined -Dbenchmarks=disabled
meson test -C build-san
```

Notes:

- MemorySanitizer only exists in Clang, so a `memory` build must use
  `CC=clang`. GCC does not support it.
- ASan and MSan cannot be combined in one build. For the classic combo use
  `-Dsanitizers=address,undefined`; it runs the full test suite, including
  the Criterion unit tests, which then run with ASan+UBSan checks of their
  own.
- In a `memory` build the `Unitary Tests` suite is skipped: Criterion and its
  system dependency libgit2 are not instrumented, so MSan reports false
  errors inside their code, and the Criterion test sandbox then crashes. The
  `c11-public-api` test still runs and checks the library itself.
- `memory` builds link the shared library with `-Wl,-z,undefs`: Clang never
  links the MSan runtime into shared libraries (only into executables), so
  `libmatcha.so` keeps its MSan symbols undefined and the instrumented
  executable provides them at run time.
- Pass `-Dbenchmarks=disabled` to Clang builds. The vendored VectorScan
  5.4.14 does not compile with recent Clang versions (a pre-existing issue,
  not caused by the sanitizers). The default `auto` keeps the old behavior
  for GCC builds.

## How to benchmark

The benchmark compares four ways of finding a byte string in a buffer:

| Name | What it is |
|---|---|
| `matcha_scan` | this library |
| `strstr` | the plain C library function |
| `vectorscan` | VectorScan (Hyperscan), built from a subproject |
| `stringzilla` | StringZilla, built from a subproject |

For a reproducible full run, the benchmark driver builds the configured
variants — by default static-dispatch SSE2 and AVX2, with the library build
options selectable (`--dispatch`, `--isas`, `--param-checks`,
`--optimization`) — runs every binary pinned to quiet CPUs, and writes GB/s
tables, per-call overhead and geomeans to
`benchmarks/results/<timestamp>/report.md`:

```sh
uv run --project benchmarks/bench bench
```

Flags (CPU selection, repetitions, filters, library build options) and the
standard regression-gate command are documented in
`benchmarks/bench/README.md`.

The manual way builds the default runtime-dispatch library and runs google
benchmark through the test suite:

```sh
meson test -C build --benchmark
```

Each test prints the time per scan and a `bytes_per_second` value. Higher is
better.

Notes:

- The whole benchmark needs Google Benchmark installed. Without it, the
  benchmark is skipped.
- VectorScan also needs CMake, Ragel and Boost headers. Without them, it is
  skipped and the other engines still run. VectorScan is built with the same
  `dispatch` mode that you chose for Matcha.
- StringZilla is downloaded and built automatically, nothing to install.

You can also run the benchmark program directly and filter what you want to
measure:

```sh
./build/benchmarks/matcha-bench --benchmark_filter='needle_len:16'
./build/benchmarks/matcha-bench --benchmark_filter='(matcha_scan|stringzilla|vectorscan)/find'
```

Useful extra flags:

| Flag | What it does |
|---|---|
| `--benchmark_filter=<regex>` | run only matching tests |
| `--benchmark_list_tests` | show all test names |
| `--benchmark_min_time=<s>` | run each test for at least this many seconds |

Example output (one machine, 64 KiB buffer, 16-byte needle, keep in mind that
your numbers will be different):

```
matcha_scan/miss/data_len:65536    bytes_per_second=30.16Gi/s
stringzilla/miss/data_len:65536    bytes_per_second=19.76Gi/s
vectorscan/miss/data_len:65536     bytes_per_second=27.63Gi/s
strstr/miss/data_len:65536         bytes_per_second=14.03Gi/s
```

## Project layout

```
lib/Matcha/     public headers (the API you use)
src/            the library code (SIMD kernels live in src/spm)
tests/          unit tests
benchmarks/     the benchmark against strstr, VectorScan and StringZilla
subprojects/    downloaded sources for VectorScan and StringZilla
```
