#!/usr/bin/env python3
"""Performance benchmark: phasar vs PSRCHAVE for common operations."""
import subprocess, time, os, sys

PSRC = os.environ.get("PSRCHIVE_BIN", "/home/zhangyazhou/Pulsar/bin")
PHASAR = os.environ.get("PHASAR_BIN", "build/release/apps")
TEST_FILE = sys.argv[1] if len(sys.argv) > 1 else None

if not TEST_FILE or not os.path.exists(TEST_FILE):
    print("Usage: python3 benchmarks/bench_ops.py <archive.fits>")
    sys.exit(1)

def time_cmd(cmd, n=3):
    times = []
    for _ in range(n):
        t0 = time.monotonic()
        subprocess.run(cmd, shell=True, capture_output=True)
        times.append(time.monotonic() - t0)
    return min(times)

tests = [
    ("load (full)", f"{PSRC}/psrstat -q {TEST_FILE}", f"{PHASAR}/psrinspect {TEST_FILE}"),
    ("dedisperse", f"{PSRC}/pam -D -e /tmp/bench_D {TEST_FILE}", f"{PHASAR}/psrprocess {TEST_FILE} -D -e /tmp/bench_D"),
    ("scrunch FTp", f"{PSRC}/pam -FTp -e /tmp/bench_F {TEST_FILE}", f"{PHASAR}/psrprocess {TEST_FILE} -FTp -e /tmp/bench_F"),
]

print(f"{'Operation':<20} {'PSRCHIVE (s)':>14} {'Phasar (s)':>14} {'Speedup':>8}")
print("-" * 58)
for name, psr_cmd, ph_cmd in tests:
    psr_t = time_cmd(psr_cmd)
    ph_t = time_cmd(ph_cmd)
    speedup = psr_t / ph_t if ph_t > 0 else float('inf')
    print(f"{name:<20} {psr_t:>14.4f} {ph_t:>14.4f} {speedup:>7.2f}x")
