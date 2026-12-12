#pragma once

#include <cstddef>

#include "phasar/core/archive.hpp"
#include "phasar/core/predictor.hpp"

namespace phasar::ops {

struct FscrunchOptions {
    std::size_t factor          = 0;     // 0 = scrunch all channels into 1
    bool        auto_dedisperse = true;  // Dedisperse groups if !dedispersed && dm != 0
    bool        record_history  = true;
};

struct TscrunchOptions {
    std::size_t           factor         = 0;        // 0 = scrunch all subints into 1
    const PhasePredictor* predictor      = nullptr;  // Optional phase alignment before sum
    bool                  record_history = true;
};

/// Weighted frequency scrunch skipping zero-weight channels.
void fscrunch(Archive& arch, const FscrunchOptions& opt = {}, const ExecutionContext& ctx = {});
inline void fscrunch(Archive& arch, std::size_t factor, const ExecutionContext& ctx = {}) {
    FscrunchOptions opt;
    opt.factor = factor;
    fscrunch(arch, opt, ctx);
}

/// Weighted time scrunch skipping zero-weight channels.
void tscrunch(Archive& arch, const TscrunchOptions& opt = {}, const ExecutionContext& ctx = {});
inline void tscrunch(Archive& arch, std::size_t factor, const ExecutionContext& ctx = {}) {
    TscrunchOptions opt;
    opt.factor = factor;
    tscrunch(arch, opt, ctx);
}

/// Collapse polarizations to total intensity (AA+BB for Coherence/PPQQ; pol 0 for Stokes).
void pscrunch(Archive& arch, bool record_history = true);

/// Scrunch adjacent phase bins by integer factor (nbin must be divisible by factor).
void bscrunch(Archive& arch, std::size_t factor, bool record_history = true);

/// Scrunch to target nbin (uses bin averaging if divisible, else Fourier truncation).
void bscrunch_to_nbin(Archive& arch, std::size_t target_nbin, bool record_history = true);

} // namespace phasar::ops
