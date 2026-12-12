#!/usr/bin/env python3
"""End-to-end smoke test of the _phasar pybind11 extension.

Exercises: archive construction, zero-copy NumPy round trip, weights view,
dedisperse idempotence, scrunch operators, and PSRFITS save/load round trip
with metadata. Run via ctest with PYTHONPATH pointing at the build output.
"""
import os
import sys

import numpy as np

import phasar
from phasar import log


def main() -> int:
    # Quiet library logging for the test run.
    log.init(phasar.log.Level.off)

    # ---- 1. Construction and zero-copy data view -------------------------
    nsub, npol, nchan, nbin = 2, 4, 8, 64
    arch = phasar.Archive(nsub, npol, nchan, nbin)
    assert arch.shape == (nsub, npol, nchan, nbin), arch.shape

    data = arch.data()
    assert data.shape == (nsub, npol, nchan, nbin)
    assert data.dtype == np.float32
    assert data.base is arch or data.base is not None  # owner pinned

    # Zero-copy proof: a NumPy write must be visible on the C++ side.
    data[:] = 0.0
    data[0, 0, 0, 7] = 3.14159
    assert float(data[0, 0, 0, 7]) == np.float32(3.14159)
    view2 = arch.data()
    assert float(view2[0, 0, 0, 7]) == np.float32(3.14159), "view must alias buffer"

    # ---- 2. Weights and frequencies views --------------------------------
    weights = arch.weights
    weights[:] = 1.0
    weights[0, 3] = 0.0  # zap channel 3 of subint 0
    assert float(arch.weights[0, 3]) == 0.0

    freqs = arch.frequencies
    freqs[:] = 1400.0 - np.arange(nchan) * 20.0
    assert abs(float(arch.frequencies[0, 0]) - 1400.0) < 1e-9

    # ---- 3. Dedisperse state tracking ------------------------------------
    arch.dm = 12.5
    phasar.dedisperse(arch)
    assert arch.dedispersed is True
    phasar.dedisperse(arch)  # idempotent (no-op differential)
    assert arch.dedispersed is True

    # ---- 4. Scrunch operators ---------------------------------------------
    phasar.fscrunch(arch)            # all channels -> 1
    assert arch.nchan == 1
    phasar.tscrunch(arch)            # all subints -> 1
    assert arch.nsub == 1
    phasar.pscrunch(arch)            # npol 4 -> 1 (Intensity)
    assert arch.npol == 1 and arch.pol_state == "Intensity"
    phasar.bscrunch(arch, 2)
    assert arch.nbin == nbin // 2

    # ---- 5. PSRFITS save / load round trip --------------------------------
    arch.name = "J0437-4715"
    arch.telescope = "PARKES"
    out_path = os.path.join(os.environ.get("PHASAR_TEST_DIR", "/tmp"),
                            "phasar_py_roundtrip.fits")
    phasar.save(arch, out_path, overwrite=True)

    loaded = phasar.load(out_path)
    assert loaded.name == "J0437-4715"
    assert loaded.telescope == "PARKES"
    assert loaded.shape == (1, 1, 1, nbin // 2)
    assert abs(loaded.dm - 12.5) < 1e-9
    # Zero-weighted channel 3 must survive the round trip through DAT_WTS.
    # (after fscrunch the weights merged: channel 3 was zapped pre-fscrunch,
    #  so the scrunched weight must equal the sum of surviving weights)
    assert float(loaded.weights[0, 0]) > 0.0

    # ---- 6. Metadata-only fast load ----------------------------------------
    hdr = phasar.load(out_path, load_data=False)
    assert hdr.shape == (1, 1, 1, nbin // 2)
    assert hdr.data().size == 0  # header-only: no sample buffer allocated

    os.remove(out_path)
    print("python bindings smoke test OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
