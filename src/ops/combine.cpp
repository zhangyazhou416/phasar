#include "phasar/ops/combine.hpp"

#include <algorithm>
#include <cstring>
#include <numeric>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::ops {

Archive merge_time(const std::vector<const Archive*>& archives, bool sort_by_epoch) {
    if (archives.empty()) {
        throw Error(ErrorCode::InvalidArgument, "merge_time requires at least one archive");
    }

    const Archive& first = *archives[0];
    first.validate();
    const std::size_t npol  = first.npol();
    const std::size_t nchan = first.nchan();
    const std::size_t nbin  = first.nbin();

    std::vector<const Archive*> ordered = archives;
    for (const Archive* a : ordered) {
        if (a == nullptr) {
            throw Error(ErrorCode::InvalidArgument, "merge_time encountered null archive pointer");
        }
        a->validate();
        if (!a->has_data()) {
            throw Error(ErrorCode::InvalidState, "merge_time requires full data archives");
        }
        if (a->npol() != npol || a->nchan() != nchan || a->nbin() != nbin) {
            throw Error(ErrorCode::InvalidArgument,
                        "merge_time shape mismatch: npol/nchan/nbin must match across inputs");
        }
    }

    if (sort_by_epoch) {
        std::stable_sort(ordered.begin(), ordered.end(), [](const Archive* a, const Archive* b) {
            const MJD ea = a->epochs.empty() ? a->meta.start_epoch : a->epochs.front();
            const MJD eb = b->epochs.empty() ? b->meta.start_epoch : b->epochs.front();
            return ea < eb;
        });
    }

    std::size_t total_nsub = 0;
    bool        all_have_pointing = true;
    for (const Archive* a : ordered) {
        total_nsub += a->nsub();
        if (!a->meta.pointing.has_value()) {
            all_have_pointing = false;
        }
    }

    Archive out(total_nsub, npol, nchan, nbin);
    out.meta       = ordered[0]->meta;
    out.state      = ordered[0]->state;
    out.history    = ordered[0]->history;
    out.extensions = ordered[0]->extensions;
    if (all_have_pointing) {
        SubintPointing pt;
        pt.resize(total_nsub);
        out.meta.pointing = std::move(pt);
    } else {
        out.meta.pointing.reset();
    }

    const std::size_t samples_per_sub = npol * nchan * nbin;
    std::size_t       dst_sub         = 0;

    for (const Archive* a : ordered) {
        for (std::size_t isub = 0; isub < a->nsub(); ++isub, ++dst_sub) {
            out.epochs[dst_sub]          = a->epochs[isub];
            out.durations_sec[dst_sub]   = a->durations_sec[isub];
            out.folding_periods[dst_sub] = a->folding_periods[isub];

            std::memcpy(&out.weights[dst_sub * nchan], &a->weights[isub * nchan],
                        nchan * sizeof(float));
            std::memcpy(&out.freqs_mhz[dst_sub * nchan], &a->freqs_mhz[isub * nchan],
                        nchan * sizeof(double));
            std::memcpy(out.profile_ptr(dst_sub, 0, 0), a->profile_ptr(isub, 0, 0),
                        samples_per_sub * sizeof(float));

            if (all_have_pointing) {
                const auto& spt = *a->meta.pointing;
                auto&       dpt = *out.meta.pointing;
                dpt.lst_sec[dst_sub]     = spt.lst_sec[isub];
                dpt.ra_deg[dst_sub]      = spt.ra_deg[isub];
                dpt.dec_deg[dst_sub]     = spt.dec_deg[isub];
                dpt.glon_deg[dst_sub]    = spt.glon_deg[isub];
                dpt.glat_deg[dst_sub]    = spt.glat_deg[isub];
                dpt.fd_ang_deg[dst_sub]  = spt.fd_ang_deg[isub];
                dpt.pos_ang_deg[dst_sub] = spt.pos_ang_deg[isub];
                dpt.par_ang_deg[dst_sub] = spt.par_ang_deg[isub];
                dpt.tel_az_deg[dst_sub]  = spt.tel_az_deg[isub];
                dpt.tel_zen_deg[dst_sub] = spt.tel_zen_deg[isub];
                dpt.aux_dm[dst_sub]      = spt.aux_dm[isub];
                dpt.aux_rm[dst_sub]      = spt.aux_rm[isub];
            }
        }
    }

    out.record_history("merge_time", "{\"inputs\":" + std::to_string(ordered.size()) + "}");
    PHASAR_LOG_INFO("ops", "merge_time: {} archives -> nsub={}", ordered.size(), total_nsub);
    return out;
}

Archive merge_freq(const std::vector<const Archive*>& archives) {
    if (archives.empty()) {
        throw Error(ErrorCode::InvalidArgument, "merge_freq requires at least one archive");
    }

    const Archive& first = *archives[0];
    first.validate();
    const std::size_t nsub = first.nsub();
    const std::size_t npol = first.npol();
    const std::size_t nbin = first.nbin();

    std::size_t total_nchan = 0;
    double      total_bw    = 0.0;
    for (const Archive* a : archives) {
        if (a == nullptr) {
            throw Error(ErrorCode::InvalidArgument, "merge_freq encountered null archive pointer");
        }
        a->validate();
        if (!a->has_data()) {
            throw Error(ErrorCode::InvalidState, "merge_freq requires full data archives");
        }
        if (a->nsub() != nsub || a->npol() != npol || a->nbin() != nbin) {
            throw Error(ErrorCode::InvalidArgument,
                        "merge_freq shape mismatch: nsub/npol/nbin must match across inputs");
        }
        total_nchan += a->nchan();
        total_bw    += a->meta.bandwidth_mhz;
    }

    Archive out(nsub, npol, total_nchan, nbin);
    out.meta               = first.meta;
    out.meta.bandwidth_mhz = total_bw;
    out.state              = first.state;
    out.history            = first.history;
    out.extensions         = first.extensions;
    out.epochs             = first.epochs;
    out.durations_sec      = first.durations_sec;
    out.folding_periods    = first.folding_periods;

    std::size_t chan_offset = 0;
    for (const Archive* a : archives) {
        const std::size_t nc = a->nchan();
        for (std::size_t isub = 0; isub < nsub; ++isub) {
            std::memcpy(&out.weights[isub * total_nchan + chan_offset],
                        &a->weights[isub * nc], nc * sizeof(float));
            std::memcpy(&out.freqs_mhz[isub * total_nchan + chan_offset],
                        &a->freqs_mhz[isub * nc], nc * sizeof(double));
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                std::memcpy(out.profile_ptr(isub, ipol, chan_offset),
                            a->profile_ptr(isub, ipol, 0),
                            nc * nbin * sizeof(float));
            }
        }
        chan_offset += nc;
    }

    out.meta.centre_freq_mhz = out.weighted_centre_freq_mhz();
    out.record_history("merge_freq", "{\"inputs\":" + std::to_string(archives.size()) + "}");
    PHASAR_LOG_INFO("ops", "merge_freq: {} archives -> nchan={}", archives.size(), total_nchan);
    return out;
}

std::vector<Archive> split_time(const Archive& arch, std::size_t subints_per_chunk) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "split_time requires full data archive");
    }
    if (subints_per_chunk == 0) {
        throw Error(ErrorCode::InvalidArgument, "subints_per_chunk must be >= 1");
    }

    const std::size_t nsub            = arch.nsub();
    const std::size_t npol            = arch.npol();
    const std::size_t nchan           = arch.nchan();
    const std::size_t nbin            = arch.nbin();
    const std::size_t samples_per_sub = npol * nchan * nbin;

    std::vector<Archive> chunks;
    for (std::size_t s0 = 0; s0 < nsub; s0 += subints_per_chunk) {
        const std::size_t count = std::min(subints_per_chunk, nsub - s0);
        Archive           c(count, npol, nchan, nbin);
        c.meta       = arch.meta;
        c.state      = arch.state;
        c.history    = arch.history;
        c.extensions = arch.extensions;
        if (arch.meta.pointing.has_value()) {
            c.meta.pointing->resize(count);
        }

        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t src = s0 + i;
            c.epochs[i]           = arch.epochs[src];
            c.durations_sec[i]    = arch.durations_sec[src];
            c.folding_periods[i]  = arch.folding_periods[src];
            std::memcpy(&c.weights[i * nchan], &arch.weights[src * nchan], nchan * sizeof(float));
            std::memcpy(&c.freqs_mhz[i * nchan], &arch.freqs_mhz[src * nchan],
                        nchan * sizeof(double));
            std::memcpy(c.profile_ptr(i, 0, 0), arch.profile_ptr(src, 0, 0),
                        samples_per_sub * sizeof(float));

            if (arch.meta.pointing.has_value()) {
                const auto& spt = *arch.meta.pointing;
                auto&       dpt = *c.meta.pointing;
                dpt.lst_sec[i]     = spt.lst_sec[src];
                dpt.ra_deg[i]      = spt.ra_deg[src];
                dpt.dec_deg[i]     = spt.dec_deg[src];
                dpt.glon_deg[i]    = spt.glon_deg[src];
                dpt.glat_deg[i]    = spt.glat_deg[src];
                dpt.fd_ang_deg[i]  = spt.fd_ang_deg[src];
                dpt.pos_ang_deg[i] = spt.pos_ang_deg[src];
                dpt.par_ang_deg[i] = spt.par_ang_deg[src];
                dpt.tel_az_deg[i]  = spt.tel_az_deg[src];
                dpt.tel_zen_deg[i] = spt.tel_zen_deg[src];
                dpt.aux_dm[i]      = spt.aux_dm[src];
                dpt.aux_rm[i]      = spt.aux_rm[src];
            }
        }
        c.meta.start_epoch = c.epochs.front();
        c.record_history("split_time", "{\"subints_per_chunk\":" +
                                           std::to_string(subints_per_chunk) + "}");
        chunks.push_back(std::move(c));
    }

    PHASAR_LOG_INFO("ops", "split_time: nsub={} -> {} chunks", nsub, chunks.size());
    return chunks;
}

std::vector<Archive> split_freq(const Archive& arch, std::size_t chans_per_chunk) {
    arch.validate();
    if (!arch.has_data()) {
        throw Error(ErrorCode::InvalidState, "split_freq requires full data archive");
    }
    if (chans_per_chunk == 0) {
        throw Error(ErrorCode::InvalidArgument, "chans_per_chunk must be >= 1");
    }

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    std::vector<Archive> chunks;
    for (std::size_t c0 = 0; c0 < nchan; c0 += chans_per_chunk) {
        const std::size_t count = std::min(chans_per_chunk, nchan - c0);
        Archive           c(nsub, npol, count, nbin);
        c.meta               = arch.meta;
        c.meta.bandwidth_mhz = arch.meta.bandwidth_mhz *
                               (static_cast<double>(count) / static_cast<double>(nchan));
        c.state              = arch.state;
        c.history            = arch.history;
        c.extensions         = arch.extensions;
        c.epochs             = arch.epochs;
        c.durations_sec      = arch.durations_sec;
        c.folding_periods    = arch.folding_periods;

        for (std::size_t isub = 0; isub < nsub; ++isub) {
            std::memcpy(&c.weights[isub * count], &arch.weights[isub * nchan + c0],
                        count * sizeof(float));
            std::memcpy(&c.freqs_mhz[isub * count], &arch.freqs_mhz[isub * nchan + c0],
                        count * sizeof(double));
            for (std::size_t ipol = 0; ipol < npol; ++ipol) {
                std::memcpy(c.profile_ptr(isub, ipol, 0), arch.profile_ptr(isub, ipol, c0),
                            count * nbin * sizeof(float));
            }
        }
        c.meta.centre_freq_mhz = c.weighted_centre_freq_mhz();
        c.record_history("split_freq", "{\"chans_per_chunk\":" +
                                           std::to_string(chans_per_chunk) + "}");
        chunks.push_back(std::move(c));
    }

    PHASAR_LOG_INFO("ops", "split_freq: nchan={} -> {} chunks", nchan, chunks.size());
    return chunks;
}

} // namespace phasar::ops
