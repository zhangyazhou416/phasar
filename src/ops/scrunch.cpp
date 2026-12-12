#include "phasar/ops/scrunch.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>
#include <sstream>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/ops/dispersion.hpp"
#include "phasar/ops/fft.hpp"

namespace phasar::ops {

void fscrunch(Archive& arch, const FscrunchOptions& opt, const ExecutionContext& ctx) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot fscrunch header-only Archive");
    }

    log::detail::ScopedTimer timer("ops", "fscrunch");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (nchan <= 1) {
        return;
    }

    const std::size_t factor = (opt.factor == 0 || opt.factor >= nchan) ? nchan : opt.factor;
    if (factor == 1) {
        return;
    }

    // Match PSRCHIVE FrequencyIntegrate: auto-dedisperse before collapsing channels if needed.
    if (opt.auto_dedisperse && !arch.state.dedispersed && arch.state.dm != 0.0) {
        DedisperseOptions dopt;
        dopt.record_history = false;
        dedisperse(arch, dopt, ctx);
    }

    const std::size_t out_nchan = (nchan + factor - 1) / factor;
    PHASAR_LOG_DEBUG("ops", "fscrunch grouping: {} input channel(s) per output channel "
                    "(last group may be partial)", factor);

    Archive out(nsub, npol, out_nchan, nbin);
    out.meta            = arch.meta;
    out.state           = arch.state;
    out.history         = arch.history;
    out.extensions      = arch.extensions;
    out.epochs          = arch.epochs;
    out.durations_sec   = arch.durations_sec;
    out.folding_periods = arch.folding_periods;

    std::vector<double> accum(nbin);

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t oc = 0; oc < out_nchan; ++oc) {
            const std::size_t c_start = oc * factor;
            const std::size_t c_end   = std::min(c_start + factor, nchan);

            double w_sum     = 0.0;
            double wf_sum    = 0.0;
            double plain_f   = 0.0;
            for (std::size_t ic = c_start; ic < c_end; ++ic) {
                plain_f += arch.freq_mhz(isub, ic);
                const float w = arch.weight(isub, ic);
                if (w > 0.0f) {
                    w_sum  += static_cast<double>(w);
                    wf_sum += static_cast<double>(w) * arch.freq_mhz(isub, ic);
                }
            }

            out.weight(isub, oc)   = static_cast<float>(w_sum);
            out.freq_mhz(isub, oc) = (w_sum > 0.0)
                                         ? (wf_sum / w_sum)
                                         : (plain_f / static_cast<double>(c_end - c_start));

            if (w_sum <= 0.0) {
                continue;
            }
            const double inv_w = 1.0 / w_sum;

            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                std::fill(accum.begin(), accum.end(), 0.0);
                for (std::size_t ic = c_start; ic < c_end; ++ic) {
                    const float w = arch.weight(isub, ic);
                    if (w <= 0.0f) {
                        continue;
                    }
                    const double wd  = static_cast<double>(w);
                    const float* src = arch.profile_ptr(isub, ipol, ic);
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                        accum[ibin] += wd * static_cast<double>(src[ibin]);
                    }
                }
                float* dst = out.profile_ptr(isub, ipol, oc);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    dst[ibin] = static_cast<float>(accum[ibin] * inv_w);
                }
            }
        }
    }

    arch = std::move(out);
    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"factor\":" << factor << ",\"out_nchan\":" << out_nchan << "}";
        arch.record_history("fscrunch", oss.str());
    }

    PHASAR_LOG_INFO("ops", "fscrunch: nchan {} -> {} ({:.2f} ms)",
                    nchan, out_nchan, timer.elapsed_ms());
}

void tscrunch(Archive& arch, const TscrunchOptions& opt, const ExecutionContext&) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot tscrunch header-only Archive");
    }

    log::detail::ScopedTimer timer("ops", "tscrunch");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (nsub <= 1) {
        return;
    }

    const std::size_t factor = (opt.factor == 0 || opt.factor >= nsub) ? nsub : opt.factor;
    if (factor == 1) {
        return;
    }

    const std::size_t out_nsub = (nsub + factor - 1) / factor;
    PHASAR_LOG_DEBUG("ops", "tscrunch grouping: {} input subint(s) per output subint "
                    "(last group may be partial)", factor);

    Archive out(out_nsub, npol, nchan, nbin);
    out.meta       = arch.meta;
    out.state      = arch.state;
    out.history    = arch.history;
    out.extensions = arch.extensions;
    if (out.meta.pointing.has_value()) {
        out.meta.pointing->resize(out_nsub);
    }

    std::vector<double> accum(nbin);
    std::vector<float>  rot_tmp(opt.predictor != nullptr ? nbin : 0);
    std::unique_ptr<FftWorkspace> ws;
    if (opt.predictor != nullptr && nbin > 1) {
        ws = std::make_unique<FftWorkspace>(nbin);
    }

    for (std::size_t os = 0; os < out_nsub; ++os) {
        const std::size_t s_start = os * factor;
        const std::size_t s_end   = std::min(s_start + factor, nsub);

        double total_dur     = 0.0;
        double dur_offs_sum  = 0.0;
        double dur_pfold_sum = 0.0;
        double plain_offs    = 0.0;
        double plain_pfold   = 0.0;
        const MJD& ref_ep    = arch.epochs[s_start];

        for (std::size_t is = s_start; is < s_end; ++is) {
            const double d   = arch.durations_sec[is];
            const double dt  = arch.epochs[is].diff_seconds(ref_ep);
            total_dur       += d;
            dur_offs_sum    += d * dt;
            dur_pfold_sum   += d * arch.folding_periods[is];
            plain_offs      += dt;
            plain_pfold     += arch.folding_periods[is];
        }

        const double count_d   = static_cast<double>(s_end - s_start);
        out.durations_sec[os]  = total_dur;
        out.epochs[os]         = ref_ep.add_seconds(total_dur > 0.0 ? (dur_offs_sum / total_dur)
                                                                    : (plain_offs / count_d));
        out.folding_periods[os] =
            total_dur > 0.0 ? (dur_pfold_sum / total_dur) : (plain_pfold / count_d);

        // Average optional pointing fields across subints in group
        if (arch.meta.pointing.has_value() && out.meta.pointing.has_value()) {
            const auto& src_pt = *arch.meta.pointing;
            auto&       dst_pt = *out.meta.pointing;
            const auto avg_d   = [&](const std::vector<double>& v) {
                double s = 0.0;
                for (std::size_t is = s_start; is < s_end; ++is) s += v[is];
                return s / count_d;
            };
            const auto avg_f = [&](const std::vector<float>& v) {
                double s = 0.0;
                for (std::size_t is = s_start; is < s_end; ++is) s += static_cast<double>(v[is]);
                return static_cast<float>(s / count_d);
            };
            dst_pt.lst_sec[os]     = avg_d(src_pt.lst_sec);
            dst_pt.ra_deg[os]      = avg_d(src_pt.ra_deg);
            dst_pt.dec_deg[os]     = avg_d(src_pt.dec_deg);
            dst_pt.glon_deg[os]    = avg_d(src_pt.glon_deg);
            dst_pt.glat_deg[os]    = avg_d(src_pt.glat_deg);
            dst_pt.fd_ang_deg[os]  = avg_f(src_pt.fd_ang_deg);
            dst_pt.pos_ang_deg[os] = avg_f(src_pt.pos_ang_deg);
            dst_pt.par_ang_deg[os] = avg_f(src_pt.par_ang_deg);
            dst_pt.tel_az_deg[os]  = avg_f(src_pt.tel_az_deg);
            dst_pt.tel_zen_deg[os] = avg_f(src_pt.tel_zen_deg);
            dst_pt.aux_dm[os]      = avg_d(src_pt.aux_dm);
            dst_pt.aux_rm[os]      = avg_d(src_pt.aux_rm);
        }

        for (std::size_t ic = 0; ic < nchan; ++ic) {
            double w_sum   = 0.0;
            double wf_sum  = 0.0;
            double plain_f = 0.0;
            for (std::size_t is = s_start; is < s_end; ++is) {
                plain_f += arch.freq_mhz(is, ic);
                const float w = arch.weight(is, ic);
                if (w > 0.0f) {
                    w_sum  += static_cast<double>(w);
                    wf_sum += static_cast<double>(w) * arch.freq_mhz(is, ic);
                }
            }

            out.weight(os, ic)   = static_cast<float>(w_sum);
            out.freq_mhz(os, ic) = (w_sum > 0.0) ? (wf_sum / w_sum) : (plain_f / count_d);

            if (w_sum <= 0.0) {
                continue;
            }
            const double inv_w = 1.0 / w_sum;

            const double out_freq = out.freq_mhz(os, ic);
            Phase ref_phase{};
            if (opt.predictor != nullptr) {
                ref_phase = opt.predictor->phase(out.epochs[os], out_freq);
            }

            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                std::fill(accum.begin(), accum.end(), 0.0);
                for (std::size_t is = s_start; is < s_end; ++is) {
                    const float w = arch.weight(is, ic);
                    if (w <= 0.0f) {
                        continue;
                    }
                    const double wd  = static_cast<double>(w);
                    const float* src = arch.profile_ptr(is, ipol, ic);

                    if (ws != nullptr) {
                        const Phase  p     = opt.predictor->phase(arch.epochs[is], arch.freq_mhz(is, ic));
                        const double dturn = p.diff_turns(ref_phase);
                        std::memcpy(rot_tmp.data(), src, nbin * sizeof(float));
                        ws->rotate_phase(rot_tmp.data(), dturn);
                        src = rot_tmp.data();
                    }

                    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                        accum[ibin] += wd * static_cast<double>(src[ibin]);
                    }
                }
                float* dst = out.profile_ptr(os, ipol, ic);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    dst[ibin] = static_cast<float>(accum[ibin] * inv_w);
                }
            }
        }
    }

    arch = std::move(out);
    if (opt.record_history) {
        std::ostringstream oss;
        oss << "{\"factor\":" << factor << ",\"out_nsub\":" << out_nsub << "}";
        arch.record_history("tscrunch", oss.str());
    }

    PHASAR_LOG_INFO("ops", "tscrunch: nsub {} -> {} ({:.2f} ms)",
                    nsub, out_nsub, timer.elapsed_ms());
}

void pscrunch(Archive& arch, bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot pscrunch header-only Archive");
    }

    log::detail::ScopedTimer timer("ops", "pscrunch");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (npol <= 1) {
        arch.state.pol_state = PolState::Intensity;
        return;
    }

    const bool sum_aa_bb = (arch.state.pol_state == PolState::Coherence ||
                            arch.state.pol_state == PolState::PPQQ);
    if (sum_aa_bb && npol < 2) {
        PHASAR_THROW(InvalidState, "pscrunch on Coherence/PPQQ requires npol >= 2");
    }

    Archive out(nsub, 1, nchan, nbin);
    out.meta            = arch.meta;
    out.state           = arch.state;
    out.state.pol_state = PolState::Intensity;
    out.history         = arch.history;
    out.extensions      = arch.extensions;
    out.weights         = arch.weights;
    out.freqs_mhz       = arch.freqs_mhz;
    out.epochs          = arch.epochs;
    out.durations_sec   = arch.durations_sec;
    out.folding_periods = arch.folding_periods;

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
            const float* p0  = arch.profile_ptr(isub, 0, ichan);
            float*       dst = out.profile_ptr(isub, 0, ichan);
            if (sum_aa_bb) {
                const float* p1 = arch.profile_ptr(isub, 1, ichan);
                for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                    dst[ibin] = p0[ibin] + p1[ibin];
                }
            } else {
                std::memcpy(dst, p0, nbin * sizeof(float));
            }
        }
    }

    arch = std::move(out);
    if (record_history) {
        arch.record_history("pscrunch", "{}");
    }

    PHASAR_LOG_INFO("ops", "pscrunch: npol {} -> 1 (sum_aa_bb={}) ({:.2f} ms)",
                    npol, sum_aa_bb, timer.elapsed_ms());
}

void bscrunch(Archive& arch, std::size_t factor, bool record_history) {
    arch.validate();
    if (!arch.has_data()) {
        PHASAR_THROW(InvalidState, "Cannot bscrunch header-only Archive");
    }
    if (factor == 0) {
        PHASAR_THROW(InvalidArgument, "bscrunch factor must be >= 1");
    }
    if (factor == 1) {
        return;
    }

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    if (nbin % factor != 0) {
        PHASAR_THROW(InvalidArgument, "bscrunch requires nbin to be divisible by factor (use bscrunch_to_nbin)");
    }

    log::detail::ScopedTimer timer("ops", "bscrunch");
    timer.dismiss();

    const std::size_t out_nbin = nbin / factor;
    const double      inv_f    = 1.0 / static_cast<double>(factor);

    Archive out(nsub, npol, nchan, out_nbin);
    out.meta            = arch.meta;
    out.state           = arch.state;
    out.history         = arch.history;
    out.extensions      = arch.extensions;
    out.weights         = arch.weights;
    out.freqs_mhz       = arch.freqs_mhz;
    out.epochs          = arch.epochs;
    out.durations_sec   = arch.durations_sec;
    out.folding_periods = arch.folding_periods;

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ipol = 0; ipol < npol; ++ipol) {
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                const float* src = arch.profile_ptr(isub, ipol, ichan);
                float*       dst = out.profile_ptr(isub, ipol, ichan);
                for (std::size_t ob = 0; ob < out_nbin; ++ob) {
                    double sum = 0.0;
                    for (std::size_t k = 0; k < factor; ++k) {
                        sum += static_cast<double>(src[ob * factor + k]);
                    }
                    dst[ob] = static_cast<float>(sum * inv_f);
                }
            }
        }
    }

    arch = std::move(out);
    if (record_history) {
        std::ostringstream oss;
        oss << "{\"factor\":" << factor << ",\"out_nbin\":" << out_nbin << "}";
        arch.record_history("bscrunch", oss.str());
    }

    PHASAR_LOG_INFO("ops", "bscrunch: nbin {} -> {} ({:.2f} ms)",
                    nbin, out_nbin, timer.elapsed_ms());
}

void bscrunch_to_nbin(Archive& arch, std::size_t target_nbin, bool record_history) {
    arch.validate();
    if (target_nbin == 0 || target_nbin > arch.nbin()) {
        PHASAR_THROW(InvalidArgument, "bscrunch_to_nbin requires 0 < target_nbin <= arch.nbin()");
    }
    if (target_nbin == arch.nbin()) {
        return;
    }
    if (arch.nbin() % target_nbin == 0) {
        bscrunch(arch, arch.nbin() / target_nbin, record_history);
        return;
    }

    log::detail::ScopedTimer timer("ops", "bscrunch_to_nbin");
    timer.dismiss();

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    Archive out(nsub, npol, nchan, target_nbin);
    out.meta            = arch.meta;
    out.state           = arch.state;
    out.history         = arch.history;
    out.extensions      = arch.extensions;
    out.weights         = arch.weights;
    out.freqs_mhz       = arch.freqs_mhz;
    out.epochs          = arch.epochs;
    out.durations_sec   = arch.durations_sec;
    out.folding_periods = arch.folding_periods;

    FftWorkspace                     ws_in(nbin);
    FftWorkspace                     ws_out(target_nbin);
    std::vector<std::complex<float>> spec_in(ws_in.complex_size());
    std::vector<std::complex<float>> spec_out(ws_out.complex_size());
    const float                      scale = static_cast<float>(target_nbin) / static_cast<float>(nbin);

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        for (std::size_t ipol = 0; ipol < npol; ++ipol) {
            for (std::size_t ichan = 0; ichan < nchan; ++ichan) {
                ws_in.forward_r2c(arch.profile_ptr(isub, ipol, ichan), spec_in.data());
                for (std::size_t k = 0; k < spec_out.size(); ++k) {
                    spec_out[k] = spec_in[k] * scale;
                }
                if (target_nbin % 2 == 0) {
                    spec_out.back() = std::complex<float>(spec_out.back().real(), 0.0f);
                }
                ws_out.inverse_c2r(spec_out.data(), out.profile_ptr(isub, ipol, ichan));
            }
        }
    }

    arch = std::move(out);
    if (record_history) {
        std::ostringstream oss;
        oss << "{\"target_nbin\":" << target_nbin << "}";
        arch.record_history("bscrunch_to_nbin", oss.str());
    }

    PHASAR_LOG_INFO("ops", "bscrunch_to_nbin: nbin {} -> {} (Fourier) ({:.2f} ms)",
                    nbin, target_nbin, timer.elapsed_ms());
}

} // namespace phasar::ops
