#!/usr/bin/env python3
"""Comprehensive performance benchmark: Phasar vs PSRCHIVE."""
import subprocess, time, os, sys, json

PSR  = os.environ.get("PSRCHIVE_BIN", "/home/zhangyazhou/Pulsar/bin")
PHA  = os.environ.get("PHASAR_BIN",  "build/release/apps")
TEST = sys.argv[1] if len(sys.argv) > 1 else None

if not TEST or not os.path.exists(TEST):
    print("Usage: python3 benchmarks/bench_all.py <archive.fits>")
    sys.exit(1)

def bench(cmd, n=5):
    """Run a command n times, return min wall-clock time in ms."""
    times = []
    for _ in range(n):
        t0 = time.monotonic()
        r = subprocess.run(cmd, shell=True, capture_output=True, timeout=30)
        if r.returncode != 0:
            return None
        times.append((time.monotonic() - t0) * 1000)
    return min(times)

# (label, psrchive_cmd, phasar_cmd)
ops = [
    ("load+stat",    f"{PSR}/psrstat -q {TEST}",
                     f"{PHA}/psrstat -q {TEST}"),
    ("dedisperse",   f"{PSR}/pam -D -e /tmp/bench_D {TEST}",
                     f"{PHA}/psrprocess {TEST} -D -o /tmp/bench_D"),
    ("scrunch FTp",  f"{PSR}/pam -DFTp -e /tmp/bench_F {TEST}",
                     f"{PHA}/psrprocess {TEST} -D -F -T -p -o /tmp/bench_F"),
    ("baseline",     f"{PSR}/pam -r -e /tmp/bench_r {TEST}",
                     f"{PHA}/psrprocess {TEST} -r -o /tmp/bench_r"),
    ("RFI zap",      f"{PSR}/paz -median -e /tmp/bench_z {TEST}",
                     f"{PHA}/psrzap {TEST} --median -e /tmp/bench_z"),
    ("RM search",    f"{PSR}/rmfit -f {TEST} -x /dev/null",
                     f"{PHA}/psrrm {TEST}"),
    ("smooth",       f"{PSR}/psrsmooth {TEST}",
                     f"{PHA}/psrsmooth {TEST} -o /tmp/bench_sm"),
]

print(f"{'Operation':<18} {'PSRCHIVE (ms)':>14} {'Phasar (ms)':>14} {'Speedup':>8}")
print("-" * 60)
for name, pcmd, hcmd in ops:
    pt = bench(pcmd)
    ht = bench(hcmd)
    if pt and ht:
        print(f"{name:<18} {pt:>14.1f} {ht:>14.1f} {pt/ht:>7.2f}×")
    else:
        status = "FAIL" if not pt else "N/A"
        print(f"{name:<18} {status:>14} {ht if ht else 'N/A':>14}")

# TOA measurement (needs template — use self as template)
print()
print("--- TOA Measurement ---")
toa_psr = bench(f"{PSR}/pat -a PGS -s {TEST} {TEST}")
toa_pha = bench(f"{PHA}/psrtoa {TEST} -s {TEST}")
if toa_psr and toa_pha:
    print(f"{'TOA (PGS)':<18} {toa_psr:>14.1f} {toa_pha:>14.1f} {toa_psr/toa_pha:>7.2f}×")
else:
    print(f"TOA: PSRCHIVE={'OK' if toa_psr else 'FAIL'} "
          f"Phasar={'OK' if toa_pha else 'FAIL'}")

# MTM (Phasar only; PSRCHIVE mtm is not a standalone CLI)
print()
print("--- MTM (Phasar only) ---")
mtm_t = bench(f"{PHA}/psrmtm {TEST} -s {TEST}")
if mtm_t:
    print(f"{'MTM full-Stokes':<18} {'—':>14} {mtm_t:>14.1f}")
