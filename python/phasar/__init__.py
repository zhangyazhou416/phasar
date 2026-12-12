"""Phasar Python bindings: zero-copy NumPy access to pulsar archives.

The heavy lifting lives in the compiled ``_phasar`` extension module; this
package re-exports its public surface under the conventional name::

    import phasar
    arch = phasar.load("obs.fits")
    arr = arch.data()          # numpy.ndarray, shape (nsub, npol, nchan, nbin),
                               # ZERO COPY — writes mutate the archive
    phasar.dedisperse(arch)
    phasar.fscrunch(arch)
    phasar.save(arch, "obs.D.ar")
"""

from _phasar import (  # noqa: F401
    Archive,
    convert_state,
    dedisperse,
    defaraday,
    fscrunch,
    load,
    log,
    pscrunch,
    remove_baseline,
    rm_synthesis,
    bscrunch,
    save,
    tscrunch,
    zap_iqr,
    zap_median,
    zap_sum_threshold,
)

__all__ = [
    "Archive",
    "bscrunch",
    "convert_state",
    "dedisperse",
    "defaraday",
    "fscrunch",
    "load",
    "log",
    "pscrunch",
    "remove_baseline",
    "rm_synthesis",
    "save",
    "tscrunch",
    "zap_iqr",
    "zap_median",
    "zap_sum_threshold",
]

__version__ = "0.1.0"
