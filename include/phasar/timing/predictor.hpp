#pragma once

#include <memory>

#include "phasar/core/archive.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/timing/chebyshev.hpp"
#include "phasar/timing/polyco.hpp"

namespace phasar {

/// Build the best available PhasePredictor for an archive:
///   1. PSRFITS POLYCO table  (PolycoExtension)  -> PolycoPredictor
///   2. tempo2 T2PREDICT text (predictor_raw)    -> Chebyshev2DPredictor
/// Throws Error(UnsupportedFormat) when the archive carries neither model.
std::unique_ptr<PhasePredictor> load_predictor(const Archive& arch);

} // namespace phasar
