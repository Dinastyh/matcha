# Matcha SPM benchmark driver

This is fully vibe coded, I will remplace it by a cleaner version latter

## Usage

```sh
# from anywhere in the repo
uv run --project benchmarks/bench bench

# or from this directory
uv run bench
```

What it does:

1. Picks a quiet CPU (isolated cpus, SMT-sibling aware; override with
   `--cpus 4,10`).
2. Configures + builds each variant (default: static SSE2 and AVX2 in
   `build-static-{sse2,avx2}`, other isas in `build-static-<isa>`) with the
   library build options below, `-Ddebug=false` and `-Dbenchmarks=enabled`.
3. Runs every `matcha-bench` binary with google/benchmark, pinned via
   `taskset`, writing JSON, logs and case lists to
   `benchmarks/results/<timestamp>/` together with an `env.txt` metadata
   snapshot.
4. Renders `report.md` (GB/s tables, per-call overhead, compiled-state
   sizes, compile cost, geomean summaries) via `report.py`.

## Flags / env

| flag | env | default |
|---|---|---|
| `--repetitions` | `BENCH_REPETITIONS` | `3` |
| `--min-time` | `BENCH_MIN_TIME` | `0.5` |
| `--cpus` | `BENCH_CPUS` | isolated cpus / `10,11` |
| `--filter` | `BENCH_FILTER` | none |

Library build options (mirroring `meson.options`; recorded per variant in
`env.txt` as `build_<tag>`):

| flag | env | default |
|---|---|---|
| `--dispatch` | `BENCH_DISPATCH` | `static` |
| `--isas` | `BENCH_ISAS` | `sse2,avx2` |
| `--param-checks` / `--no-param-checks` | `BENCH_PARAM_CHECKS` | off |
| `--optimization` | `BENCH_OPTIMIZATION` | `2` |

With `--dispatch runtime` or `ifunc`, `dispatch_isa` does not apply: a single
variant tagged `runtime`/`ifunc` is built (dir `build-<dispatch>`).

Standard run (matches the pre-P3 regression gate in
`docs/spm-algorithm-proposal.md`):

```sh
uv run --project benchmarks/bench bench --repetitions 7 --min-time 1
```

Other build configurations, e.g. runtime dispatch only:

```sh
uv run --project benchmarks/bench bench --dispatch runtime
```
