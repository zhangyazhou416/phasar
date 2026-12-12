#include "phasar/timing/predictor.hpp"

#include "phasar/core/error.hpp"

namespace phasar {

std::unique_ptr<PhasePredictor> load_predictor(const Archive& arch) {
    // Priority 1: TEMPO1 polyco table carried in a typed extension.
    if (const auto* polyco_ext = arch.extensions.get<PolycoExtension>();
        polyco_ext != nullptr && !polyco_ext->rows.empty()) {
        return std::make_unique<PolycoPredictor>(polyco_ext->rows);
    }

    // Priority 2: tempo2 ChebyModelSet text stored verbatim from T2PREDICT.
    if (arch.meta.predictor_raw.has_value() &&
        arch.meta.predictor_raw->find("ChebyModel") != std::string::npos) {
        return std::make_unique<Chebyshev2DPredictor>(
            Chebyshev2DPredictor::from_text(*arch.meta.predictor_raw));
    }

    throw Error(ErrorCode::UnsupportedFormat,
                "Archive '" + arch.meta.source_name +
                    "' carries no usable phase predictor (no POLYCO table and no "
                    "T2PREDICT ChebyModelSet text)");
}

} // namespace phasar
