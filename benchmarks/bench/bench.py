#!/usr/bin/env python3
"""Matcha SPM benchmark driver.

Replaces benchmarks/run_bench.sh: builds the selected variants (default:
static SSE2/AVX2), runs the google/benchmark binaries pinned to a quiet CPU,
captures JSON+logs under benchmarks/results/<timestamp>/ and renders the
markdown report.

The library build options of each variant are selectable: --dispatch,
--isas, --param-checks/--no-param-checks and --optimization map 1:1 to the
meson.options entries; debug info stays off, this is a benchmark tool.

Run with uv, e.g. from the repo root:
    uv run --project benchmarks/bench bench
or with the BENCH_* environment variables (BENCH_DISPATCH, BENCH_ISAS,
BENCH_PARAM_CHECKS, BENCH_OPTIMIZATION, BENCH_REPETITIONS, BENCH_MIN_TIME,
BENCH_CPUS, BENCH_FILTER) honored as flag defaults.
"""

import argparse
import os
import platform
import re
import subprocess
import sys
import time
from pathlib import Path

from report import build_report

REPO_ROOT = Path(__file__).resolve().parents[2]

AGG_SUFFIXES = ("mean", "median", "stddev", "cv")
VALID_ISAS = ("base", "sse2", "avx2", "avx512f", "neon")


def env_flag(name):
    return os.environ.get(name, "").strip().lower() in ("1", "true", "yes", "on")


def sys_read(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return None


def expand_cpus(spec):
    cpus = []
    for part in spec.replace(" ", ",").split(","):
        part = part.strip()
        if not part:
            continue
        if "-" in part:
            lo, _, hi = part.partition("-")
            cpus.extend(range(int(lo), int(hi) + 1))
        else:
            cpus.append(int(part))
    return cpus


def siblings_of(cpu):
    v = sys_read(f"/sys/devices/system/cpu/cpu{cpu}/topology/thread_siblings_list")
    return v if v is not None else str(cpu)


def core_of(cpu):
    v = sys_read(f"/sys/devices/system/cpu/cpu{cpu}/topology/core_id")
    return v if v is not None else "?"


def first_cpu(spec):
    return expand_cpus(spec)[0]


def run(cmd, quiet=False):
    result = subprocess.run(cmd, cwd=REPO_ROOT, capture_output=quiet, text=quiet)
    if result.returncode != 0:
        if quiet and result.stderr:
            sys.stderr.write(result.stderr)
        raise SystemExit(f"error: {' '.join(cmd)} failed")
    return result.stdout


def pick_cpu(args):
    isolated = sys_read("/sys/devices/system/cpu/isolated") or ""

    if args.cpus:
        couple = expand_cpus(args.cpus)
    elif isolated:
        couple = expand_cpus(isolated)[:2]
    else:
        couple = []
    if len(couple) < 2:
        couple = [10, 11]

    cpu_a, cpu_b = couple[0], couple[1]
    sib_a = siblings_of(cpu_a)
    sib_b = siblings_of(cpu_b)

    if cpu_b in expand_cpus(sib_a):
        bench_cpu = first_cpu(sib_a)
        cpu_note = (
            f"cpus {cpu_a} and {cpu_b} are SMT siblings of physical core "
            f"{core_of(cpu_a)}; benchmark pinned to thread 0 (cpu {bench_cpu}); "
            f"hyperthread sibling cpu {cpu_b} excluded"
        )
    elif first_cpu(sib_a) == cpu_a:
        bench_cpu = cpu_a
        cpu_note = (
            f"cpus {cpu_a} and {cpu_b} sit on distinct physical cores; cpu {cpu_a} "
            f"is thread 0 of core {core_of(cpu_a)} (siblings: {sib_a})"
        )
    elif first_cpu(sib_b) == cpu_b:
        bench_cpu = cpu_b
        cpu_note = (
            f"cpus {cpu_a} and {cpu_b} sit on distinct physical cores; cpu {cpu_b} "
            f"is thread 0 of core {core_of(cpu_b)} (siblings: {sib_b})"
        )
    else:
        bench_cpu = cpu_a
        cpu_note = (
            f"cpus {cpu_a} and {cpu_b} sit on distinct physical cores; neither is "
            f"thread 0 of its core (cpu {cpu_a} siblings: {sib_a}, cpu {cpu_b} "
            f"siblings: {sib_b}); using the first isolated cpu {cpu_a} alone, "
            f"never its sibling"
        )

    if isolated and bench_cpu not in expand_cpus(isolated):
        print(
            f"warning: cpu {bench_cpu} is not in the isolated set ({isolated}); "
            "results may be noisy",
            file=sys.stderr,
        )

    return bench_cpu, isolated, cpu_note


def prepare_build(directory, isa, args):
    if args.dispatch == "static":
        isa_opt = f"-Ddispatch_isa={isa}"
    else:
        # meson rejects dispatch_isa != base without static dispatch and
        # reconfigure keeps stale option values, so pin it explicitly
        isa_opt = "-Ddispatch_isa=base"
    opts = [
        f"-Ddispatch={args.dispatch}",
        isa_opt,
        f"-Dparam_checks={'true' if args.param_checks else 'false'}",
        f"-Doptimization={args.optimization}",
        "-Ddebug=false",
        "-Dbenchmarks=enabled",
    ]
    if (REPO_ROOT / directory / "build.ninja").is_file():
        run(["meson", "configure", directory, *opts], quiet=True)
    else:
        run(["meson", "setup", directory, *opts], quiet=True)
    run(["ninja", "-C", directory])


def write_env(outdir, args, variants, bench_cpu, isolated, cpu_note):
    def first_line(cmd):
        out = subprocess.run(cmd, capture_output=True, text=True)
        return out.stdout.splitlines()[0].strip() if out.stdout.splitlines() else ""

    meson_text = (REPO_ROOT / "meson.build").read_text()
    sz_wrap = (REPO_ROOT / "subprojects/stringzilla.wrap").read_text()
    vs_wrap = (REPO_ROOT / "subprojects/vectorscan.wrap").read_text()

    matcha_version = "n/a"
    m = re.search(r"^  version: '([^']*)'", meson_text, re.M)
    if m:
        matcha_version = m.group(1)

    ldd_line = first_line(["ldd", "--version"])
    glibc = "n/a"
    m = re.search(r"\d+\.\d+", ldd_line)
    if m:
        glibc = m.group(0)

    cpuinfo = sys_read("/proc/cpuinfo") or ""
    cpu_model = None
    for line in cpuinfo.splitlines():
        if line.startswith("model name"):
            cpu_model = line.partition(":")[2].strip()
            break

    fields = [
        ("date", time.strftime("%Y-%m-%d %H:%M:%S %Z")),
        ("host", f"{platform.uname().system} {platform.uname().release}"),
        ("cpu", cpu_model),
        ("isolated_cpus", isolated or "none"),
        ("benchmark_cpu", str(bench_cpu)),
        ("cpu_topology_note", cpu_note),
    ]
    gov = sys_read(f"/sys/devices/system/cpu/cpu{bench_cpu}/cpufreq/scaling_governor")
    if gov is not None:
        fields += [
            ("scaling_governor", gov),
            (
                "scaling_cur_freq_khz",
                sys_read(
                    f"/sys/devices/system/cpu/cpu{bench_cpu}/cpufreq/scaling_cur_freq"
                )
                + " (requested, may be stale on amd-pstate-epp)",
            ),
            (
                "cpuinfo_max_freq_khz",
                sys_read(
                    f"/sys/devices/system/cpu/cpu{bench_cpu}/cpufreq/cpuinfo_max_freq"
                ),
            ),
        ]
    fields += [
        ("compiler", first_line(["cc", "--version"])),
        ("meson", run(["meson", "--version"], quiet=True).strip()),
        ("ninja", run(["ninja", "--version"], quiet=True).strip()),
        (
            "matcha_version",
            matcha_version,
        ),
        (
            "stringzilla_version",
            re.search(r"v\d+\.\d+\.\d+", sz_wrap).group(0),
        ),
        (
            "vectorscan_version",
            re.search(r"\d+\.\d+\.\d+", vs_wrap).group(0),
        ),
        ("glibc", glibc),
        ("repetitions", str(args.repetitions)),
        ("min_time_s", str(args.min_time)),
    ]
    for tag, build_dir in variants:
        desc = f"{build_dir} dispatch={args.dispatch}"
        if args.dispatch == "static":
            desc += f" dispatch_isa={tag}"
        desc += (
            f" param_checks={'true' if args.param_checks else 'false'}"
            f" optimization={args.optimization}"
            " debug=false"
        )
        fields.append((f"build_{tag}", desc))
    with open(outdir / "env.txt", "w") as f:
        for key, value in fields:
            if value is not None:
                f.write(f"{key}: {value}\n")


def run_variant(build_dir, tag, outdir, args, bench_cpu):
    binary = Path(build_dir) / "benchmarks/matcha-bench"
    if not os.access(binary, os.X_OK):
        raise SystemExit(f"error: {binary} not found")

    filter_args = ["--benchmark_filter=" + args.filter] if args.filter else []
    casefile = outdir / f"bench-{tag}.cases"

    listed = run(
        [str(binary), "--benchmark_list_tests", *filter_args], quiet=True
    )
    cases = [line for line in listed.splitlines() if line.strip()]
    casefile.write_text("\n".join(cases) + ("\n" if cases else ""))
    total = len(cases)
    if total == 0:
        print(
            f"warning: no {tag} benchmarks matched"
            + (f" (filter: {args.filter})" if args.filter else ""),
            file=sys.stderr,
        )

    est = int(total * args.repetitions * args.min_time)
    print(
        f"running {tag} benchmarks on cpu {bench_cpu}: {total} benchmark cases "
        f"x {args.repetitions} repetitions (est. >= {est}s)"
    )
    start = time.monotonic()

    cmd = [
        "taskset",
        "-c",
        str(bench_cpu),
        "stdbuf",
        "-oL",
        str(binary),
        f"--benchmark_repetitions={args.repetitions}",
        f"--benchmark_min_time={args.min_time}s",
        "--benchmark_report_aggregates_only=true",
        f"--benchmark_out={outdir / f'bench-{tag}.json'}",
        "--benchmark_out_format=json",
        *filter_args,
    ]

    proc = subprocess.Popen(
        cmd, cwd=REPO_ROOT, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True
    )
    tty = sys.stderr.isatty()
    seen = set()
    done = 0
    with open(outdir / f"bench-{tag}.log", "w") as log:
        for line in proc.stdout:
            log.write(line)
            parts = line.split()
            base = parts[0] if parts else line.strip()
            is_agg = base.endswith(tuple("_" + s for s in AGG_SUFFIXES))
            if not is_agg and base not in cases:
                continue
            if is_agg:
                for suffix in AGG_SUFFIXES:
                    if base.endswith("_" + suffix):
                        base = base[: -(len(suffix) + 1)]
                        break
            if base in seen:
                continue
            seen.add(base)
            done += 1
            pct = done * 100 // total if total else 0
            elapsed = int(time.monotonic() - start)
            msg = f"[{done}/{total}] {pct:3d}% {base} ({elapsed}s elapsed)"
            if tty:
                sys.stderr.write("\r\033[K" + msg)
            else:
                print(msg, file=sys.stderr)
        proc.wait()
        if tty:
            elapsed = int(time.monotonic() - start)
            sys.stderr.write(f"\r\033[K[{done}/{total}] done in {elapsed}s\n")

    if proc.returncode != 0:
        raise SystemExit(
            f"error: {tag} benchmark run failed; see {outdir / f'bench-{tag}.log'}"
        )


def build_desc(args):
    parts = [f"dispatch={args.dispatch}"]
    parts.append("parameter checks " + ("enabled" if args.param_checks else "disabled"))
    parts.append(f"-O{args.optimization}")
    parts.append("no debug info")
    return ", ".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--dispatch",
        choices=["runtime", "ifunc", "static"],
        default=os.environ.get("BENCH_DISPATCH", "static"),
        help="matcha dispatch mode to build (env: BENCH_DISPATCH); with "
        "runtime/ifunc a single variant is built and --isas is ignored",
    )
    parser.add_argument(
        "--isas",
        default=os.environ.get("BENCH_ISAS", "sse2,avx2"),
        help="comma-separated dispatch_isa variants when dispatch=static, "
        "e.g. sse2,avx2,avx512f (env: BENCH_ISAS)",
    )
    parser.add_argument(
        "--param-checks",
        action=argparse.BooleanOptionalAction,
        default=env_flag("BENCH_PARAM_CHECKS"),
        help="enable matcha parameter checks (env: BENCH_PARAM_CHECKS)",
    )
    parser.add_argument(
        "--optimization",
        choices=["plain", "0", "g", "1", "2", "3", "s"],
        default=os.environ.get("BENCH_OPTIMIZATION", "2"),
        help="meson optimization level (env: BENCH_OPTIMIZATION)",
    )
    parser.add_argument(
        "--repetitions",
        type=int,
        default=int(os.environ.get("BENCH_REPETITIONS", "3")),
        help="google/benchmark repetitions (env: BENCH_REPETITIONS)",
    )
    parser.add_argument(
        "--min-time",
        type=float,
        default=float(os.environ.get("BENCH_MIN_TIME", "0.5")),
        help="min seconds per benchmark (env: BENCH_MIN_TIME)",
    )
    parser.add_argument(
        "--cpus",
        default=os.environ.get("BENCH_CPUS"),
        help="cpu pair spec, e.g. 4,10 (env: BENCH_CPUS)",
    )
    parser.add_argument(
        "--filter",
        default=os.environ.get("BENCH_FILTER"),
        help="--benchmark_filter value (env: BENCH_FILTER)",
    )
    args = parser.parse_args()

    os.chdir(REPO_ROOT)
    bench_cpu, isolated, cpu_note = pick_cpu(args)
    print(f"benchmark cpu: {bench_cpu}")
    print(f"topology: {cpu_note}")

    if args.dispatch == "static":
        isas = list(dict.fromkeys(s.strip() for s in args.isas.split(",") if s.strip()))
        if not isas:
            raise SystemExit("error: --isas is empty")
        unknown = [isa for isa in isas if isa not in VALID_ISAS]
        if unknown:
            raise SystemExit(
                f"error: unknown dispatch_isa {', '.join(unknown)};"
                f" valid: {', '.join(VALID_ISAS)}"
            )
        variants = [(isa, f"build-static-{isa}") for isa in isas]
    else:
        if args.isas != "sse2,avx2":
            print(
                f"note: dispatch={args.dispatch} ignores --isas; building a"
                f" single {args.dispatch} variant",
                file=sys.stderr,
            )
        variants = [(args.dispatch, f"build-{args.dispatch}")]

    for tag, build_dir in variants:
        prepare_build(build_dir, tag, args)

    outdir = Path("benchmarks/results") / time.strftime("%Y%m%d-%H%M%S")
    outdir.mkdir(parents=True)
    write_env(outdir, args, variants, bench_cpu, isolated, cpu_note)

    for tag, build_dir in variants:
        run_variant(build_dir, tag, outdir, args, bench_cpu)

    build_report(
        outdir, args.repetitions, [tag for tag, _ in variants], build_desc(args)
    )
    print("report: %s" % (outdir / "report.md").resolve())


if __name__ == "__main__":
    main()
