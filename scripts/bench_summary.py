#!/usr/bin/env python3
"""Summary of MH4U_BENCH frame-time files: python3 scripts/bench_summary.py run1.csv [run2.csv ...]"""
import statistics
import sys


def summary(times):
    worst = sorted(times, reverse=True)[:max(1, len(times) // 100)]
    mean = statistics.fmean(times)
    return {
        "frames": len(times),
        "avg_fps": 1000 / mean,
        "low_1pct_fps": 1000 / statistics.fmean(worst),
        "avg_ms": mean,
        "stdev_ms": statistics.pstdev(times),
        "max_ms": max(times),
    }


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    for path in sys.argv[1:]:
        with open(path) as f:
            times = [float(x) for x in f.read().split()[1:]]
        if not times:
            sys.exit(f"{path}: no frames")
        print(path, "  ".join(f"{k}={v:.2f}" if isinstance(v, float) else f"{k}={v}" for k, v in summary(times).items()))
