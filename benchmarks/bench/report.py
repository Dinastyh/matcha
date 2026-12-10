"""Render the markdown benchmark report from google/benchmark JSON outputs.

Ported from the Python heredoc that used to live at the end of
benchmarks/run_bench.sh; the report format is unchanged.
"""

import json
import math
import os


LIBS = ["matcha_scan", "stringzilla", "vectorscan", "strstr"]
CI_LIBS = ["matcha_scan", "stringzilla", "vectorscan", "strcasestr"]
COMBOS = (
    ("miss", "data_len"),
    ("miss", "needle_len"),
    ("find", "data_len"),
    ("find", "needle_len"),
    ("dense_miss", "needle_len"),
    ("dense_find", "needle_len"),
    ("hostile_miss", "needle_len"),
    ("hostile_find", "needle_len"),
    ("flood", "needle_len"),
    ("many_hits", "needle_len"),
    ("unaligned", "offset"),
)
CI_COMBOS = (
    ("ci_miss", "data_len"),
    ("ci_miss", "needle_len"),
    ("ci_find", "data_len"),
    ("ci_find", "needle_len"),
    ("ci_hostile_miss", "needle_len"),
    ("ci_hostile_find", "needle_len"),
    ("ci_dense_miss", "needle_len"),
    ("ci_dense_find", "needle_len"),
    ("ci_flood", "needle_len"),
    ("ci_many_hits", "needle_len"),
    ("ci_unaligned", "offset"),
)
ENV_KEYS = (
    "date",
    "host",
    "cpu",
    "isolated_cpus",
    "benchmark_cpu",
    "cpu_topology_note",
    "scaling_governor",
    "scaling_cur_freq_khz",
    "compiler",
    "meson",
    "ninja",
    "matcha_version",
    "stringzilla_version",
    "vectorscan_version",
    "glibc",
    "repetitions",
    "min_time_s",
)


def load(outdir, tag):
    path = os.path.join(outdir, "bench-%s.json" % tag)
    try:
        with open(path) as f:
            data = json.load(f)
    except (OSError, json.JSONDecodeError):
        # run_variant warns when no cases matched; an empty file is a valid
        # empty result, keep the report buildable
        return {}

    table = {}
    for entry in data.get("benchmarks", []):
        agg = entry.get("aggregate_name")
        if agg is not None and agg != "median":
            continue
        base = entry["name"]
        for suffix in (
            "/median",
            "_median",
            "/mean",
            "_mean",
            "/stddev",
            "_stddev",
            "/cv",
            "_cv",
        ):
            if base.endswith(suffix):
                base = base[: -len(suffix)]
        row = {
            "bps": (
                entry["bytes_per_second"] / 1e9
                if entry.get("bytes_per_second") is not None
                else None
            ),
            "ips": entry.get("items_per_second"),
            "db": entry.get("db_bytes"),
            "scratch": entry.get("scratch_bytes"),
            "peak": entry.get("compile_peak_bytes"),
        }
        if agg == "median" or base not in table:
            table[base] = row
    return table


def split(base):
    family, _, param = base.rpartition("/")
    lib = family.rsplit("/", 1)[0]
    kind = family.rsplit("/", 1)[1]
    pname, _, value = param.partition(":")
    return lib, kind, pname, float(value)


def values(results, tag, lib, kind, ptype):
    return sorted(
        split(base)[3]
        for base in results[tag]
        if split(base)[0] == lib and split(base)[1] == kind and split(base)[2] == ptype
    )


def row_of(results, tag, key):
    return results[tag].get(key)


def geomean(xs):
    return math.exp(sum(math.log(x) for x in xs) / len(xs)) if xs else float("nan")


def fmt(x):
    return "%.2f" % x if x == x else "n/a"


def build_report(
    outdir,
    repetitions,
    tags=("sse2", "avx2"),
    build_desc="static ISA dispatch, no parameter checks, -O2 and no debug info",
):
    outdir = str(outdir)
    results = {tag: load(outdir, tag) for tag in tags}
    with open(os.path.join(outdir, "env.txt")) as f:
        env = {}
        for line in f:
            key, _, value = line.rstrip("\n").partition(": ")
            env[key] = value

    lines = []
    lines.append("# Matcha SPM benchmark report")
    lines.append("")
    lines.append("| | |")
    lines.append("|---|---|")
    for key in ENV_KEYS + tuple("build_%s" % t for t in tags):
        if key in env:
            lines.append("| %s | %s |" % (key.replace("_", " "), env[key]))
    lines.append("")
    lines.append(
        "All numbers are median bytes_per_second over %s repetitions of google/benchmark, "
        "in GB/s, measured with the whole process pinned to the single cpu listed above "
        "(taskset). matcha, StringZilla and Vectorscan are compiled per variant with %s."
        % (repetitions, build_desc)
    )
    lines.append("")
    lines.append(
        "flood = needle repeated over the whole buffer, every position matches and is "
        "reported (max report rate); many_hits = needle inserted every 4x needle_len in "
        "random data; strstr/stringzilla enumerate all matches by advancing one byte per "
        "hit there. unaligned = scan starting at data+offset. chunk = ns per call over "
        "64-byte and 256-byte buffers, 64 calls per iteration."
    )

    summary_lines = []
    for tag in reversed(tags):
        lines.append("")
        lines.append("## %s build (GB/s)" % tag.upper())
        lines.append("")
        header = ["benchmark"] + LIBS + ["matcha/sz", "matcha/vs", "matcha/strstr"]
        lines.append("| " + " | ".join(header) + " |")
        lines.append("|" + "---|" * len(header))
        ratios = {lib: [] for lib in LIBS if lib != "matcha_scan"}
        for kind, ptype in COMBOS:
            for value in values(results, tag, "matcha_scan", kind, ptype):
                value = int(value)
                row = ["%s %s=%d" % (kind, ptype, value)]
                mrow = row_of(results, tag, "matcha_scan/%s/%s:%d" % (kind, ptype, value))
                m = mrow["bps"] if mrow and mrow["bps"] is not None else float("nan")
                row.append(fmt(m))
                for lib in LIBS[1:]:
                    r = row_of(results, tag, "%s/%s/%s:%d" % (lib, kind, ptype, value))
                    v = r["bps"] if r and r["bps"] is not None else float("nan")
                    row.append(fmt(v))
                    if v == v and m == m:
                        ratios[lib].append(m / v)
                for lib in LIBS[1:]:
                    r = row_of(results, tag, "%s/%s/%s:%d" % (lib, kind, ptype, value))
                    v = r["bps"] if r and r["bps"] is not None else float("nan")
                    row.append(
                        "%.2fx" % (m / v) if v == v and m == m and v != 0 else "n/a"
                    )
                lines.append("| " + " | ".join(row) + " |")
        parts = []
        for lib in LIBS[1:]:
            g = geomean(ratios[lib])
            wins = sum(1 for r in ratios[lib] if r > 1)
            total = len(ratios[lib])
            if total == 0:
                parts.append("%s: no matching rows" % lib)
            else:
                gs = "%.2f" % g if g == g else "n/a"
                parts.append(
                    "%s: %sx geomean (%d/%d rows faster)" % (lib, gs, wins, total)
                )
        summary_lines.append(
            "matcha vs competitors, %s build -> %s" % (tag.upper(), "; ".join(parts))
        )

    for tag in reversed(tags):
        if not any(split(k)[1].startswith("ci_") for k in results[tag]):
            continue
        lines.append("")
        lines.append("## %s build case-insensitive (GB/s)" % tag.upper())
        lines.append("")
        lines.append(
            "Same families, generators and args as the classic tables; the needle "
            "is compiled with MATCHA_SPM_CASE_INSENSITIVE, which folds bit 5 of "
            "every byte (& 0xdf). Competitors run their own caseless mode on the "
            "same buffers: vectorscan HS_FLAG_CASELESS and glibc strcasestr are "
            "ASCII-only (they find a subset of matcha's fold matches), stringzilla "
            "sz_utf8_uncased_search is Unicode-aware (it can match a few sequences "
            "matcha's byte fold does not, e.g. Greek case pairs) - ratios are "
            "indicative, not exact-semantics."
        )
        lines.append("")
        header = ["benchmark"] + CI_LIBS + [
            "matcha/%s" % lib for lib in CI_LIBS if lib != "matcha_scan"
        ]
        lines.append("| " + " | ".join(header) + " |")
        lines.append("|" + "---|" * len(header))
        ratios_ci = {lib: [] for lib in CI_LIBS if lib != "matcha_scan"}
        for kind, ptype in CI_COMBOS:
            for value in values(results, tag, "matcha_scan", kind, ptype):
                value = int(value)
                row = ["%s %s=%d" % (kind, ptype, value)]
                mrow = row_of(results, tag, "matcha_scan/%s/%s:%d" % (kind, ptype, value))
                m = mrow["bps"] if mrow and mrow["bps"] is not None else float("nan")
                row.append(fmt(m))
                for lib in CI_LIBS[1:]:
                    r = row_of(results, tag, "%s/%s/%s:%d" % (lib, kind, ptype, value))
                    v = r["bps"] if r and r["bps"] is not None else float("nan")
                    row.append(fmt(v))
                    if v == v and m == m:
                        ratios_ci[lib].append(m / v)
                for lib in CI_LIBS[1:]:
                    r = row_of(results, tag, "%s/%s/%s:%d" % (lib, kind, ptype, value))
                    v = r["bps"] if r and r["bps"] is not None else float("nan")
                    row.append(
                        "%.2fx" % (m / v) if v == v and m == m and v != 0 else "n/a"
                    )
                lines.append("| " + " | ".join(row) + " |")
        parts = []
        for lib in CI_LIBS[1:]:
            g = geomean(ratios_ci[lib])
            wins = sum(1 for r in ratios_ci[lib] if r > 1)
            total = len(ratios_ci[lib])
            if total == 0:
                parts.append("%s: no matching rows" % lib)
            else:
                gs = "%.2f" % g if g == g else "n/a"
                parts.append(
                    "%s: %sx geomean (%d/%d rows faster)" % (lib, gs, wins, total)
                )
        tax = []
        for key, r in results[tag].items():
            lib, kind, pname, value = split(key)
            if lib != "matcha_scan" or not kind.startswith("ci_") or not r["bps"]:
                continue
            classic = row_of(
                results, tag, "matcha_scan/%s/%s:%d" % (kind[3:], pname, int(value))
            )
            if classic and classic["bps"]:
                tax.append(r["bps"] / classic["bps"])
        if tax:
            parts.append(
                "CI vs classic same workload -> %sx geomean (%d rows)"
                % (("%.2f" % geomean(tax)) if tax else "n/a", len(tax))
            )
        summary_lines.append(
            "matcha case-insensitive, %s build -> %s"
            % (tag.upper(), "; ".join(parts))
        )

        chunk_values = values(results, tag, "matcha_scan", "ci_chunk", "chunk_len")
        if chunk_values:
            lines.append("")
            lines.append("| chunk_len | " + " | ".join(CI_LIBS) + " |")
            lines.append("|" + "---|" * (len(CI_LIBS) + 1))
            for value in chunk_values:
                row = ["%d" % int(value)]
                for lib in CI_LIBS:
                    r = row_of(results, tag, "%s/ci_chunk/chunk_len:%d" % (lib, int(value)))
                    ips = r["ips"] if r else None
                    row.append("%.1f" % (1e9 / ips) if ips else "n/a")
                lines.append("| " + " | ".join(row) + " |")

    for tag in reversed(tags):
        chunk_values = values(results, tag, "matcha_scan", "chunk", "chunk_len")
        if not chunk_values:
            continue
        lines.append("")
        lines.append("## %s build per-call overhead (ns/call, median)" % tag.upper())
        lines.append("")
        lines.append("| chunk_len | " + " | ".join(LIBS) + " |")
        lines.append("|" + "---|" * (len(LIBS) + 1))
        for value in chunk_values:
            row = ["%d" % int(value)]
            for lib in LIBS:
                r = row_of(results, tag, "%s/chunk/chunk_len:%d" % (lib, int(value)))
                ips = r["ips"] if r else None
                row.append("%.1f" % (1e9 / ips) if ips else "n/a")
            lines.append("| " + " | ".join(row) + " |")

    for tag in reversed(tags):
        needle_values = values(results, tag, "matcha_scan", "miss", "needle_len")
        if not needle_values:
            continue
        lines.append("")
        lines.append("## %s build compiled state (bytes, median)" % tag.upper())
        lines.append("")
        lines.append(
            "| needle_len | matcha db (+compile peak) | vectorscan db + scratch | "
            "stringzilla | strstr |"
        )
        lines.append("|---|---|---|---|---|")
        for value in needle_values:
            key = "needle_len:%d" % int(value)
            row = ["%d" % int(value)]
            for lib in ("matcha_scan", "vectorscan", "stringzilla", "strstr"):
                r = row_of(results, tag, "%s/miss/%s" % (lib, key))
                if r is None or r["db"] is None:
                    row.append("n/a")
                    continue
                db = int(r["db"] or 0)
                scratch = int(r["scratch"] or 0)
                peak = int(r["peak"] or 0)
                if lib == "matcha_scan":
                    row.append("%d (+%d)" % (db, peak))
                elif lib == "vectorscan":
                    row.append("%d + %d" % (db, scratch))
                else:
                    row.append("0")
            lines.append("| " + " | ".join(row) + " |")
        break

    for tag in reversed(tags):
        compile_ratios = {}
        for kind in ("compile", "ci_compile"):
            values_ = values(results, tag, "matcha_scan", kind, "needle_len")
            if not values_:
                continue
            compile_ratios[kind] = []
            if len(compile_ratios) == 1:
                lines.append("")
                lines.append("## %s build compile cost (ns/compile, median)" % tag.upper())
                lines.append("")
                lines.append(
                    "matcha rows time matcha_compile() on a persistent db (each "
                    "call frees, reallocates, case-folds if ci, and rebuilds the "
                    "filters); vectorscan rows time hs_compile_lit() plus "
                    "hs_free_database() (no in-place recompile exists); "
                    "stringzilla and strstr have no compile phase. db_bytes / "
                    "compile_peak_bytes for these rows are in the table above."
                )
                lines.append("")
                lines.append(
                    "| kind | needle_len | matcha_scan | vectorscan | "
                    "matcha/vectorscan |"
                )
                lines.append("|---|---|---|---|---|")
            for value in values_:
                value = int(value)
                row = [kind, "%d" % value]
                ns = {}
                for lib in ("matcha_scan", "vectorscan"):
                    r = row_of(results, tag, "%s/%s/needle_len:%d" % (lib, kind, value))
                    ips = r["ips"] if r else None
                    ns[lib] = 1e9 / ips if ips else None
                    row.append("%.1f" % ns[lib] if ns[lib] else "n/a")
                m, v = ns["matcha_scan"], ns["vectorscan"]
                if m and v:
                    row.append("%.2fx" % (v / m))
                    compile_ratios[kind].append(v / m)
                else:
                    row.append("n/a")
                lines.append("| " + " | ".join(row) + " |")
        if compile_ratios:
            parts = []
            for kind, ratios in compile_ratios.items():
                g = geomean(ratios)
                parts.append("%s: %sx geomean" % (kind, ("%.2f" % g) if g == g else "n/a"))
            summary_lines.append(
                "matcha compile vs vectorscan, %s build -> %s"
                % (tag.upper(), "; ".join(parts))
            )

    if len(set(tags)) >= 2:
        hi, lo = tags[-1], tags[0]
        cross_a = [
            results[hi][k]["bps"] / results[lo][k]["bps"]
            for k in results[hi]
            if k in results[lo]
            and results[lo][k]["bps"]
            and results[hi][k]["bps"]
        ]
        cross_g = geomean(cross_a)
        summary_lines.append(
            "matcha %s vs %s -> %sx geomean (%d rows)"
            % (hi, lo, ("%.2f" % cross_g) if cross_g == cross_g else "n/a", len(cross_a))
        )

    lines.append("")
    lines.append("## Summary")
    lines.append("")
    for s in summary_lines:
        lines.append("- %s" % s)
    lines.append("")

    report = os.path.join(outdir, "report.md")
    with open(report, "w") as f:
        f.write("\n".join(lines))
    return summary_lines
