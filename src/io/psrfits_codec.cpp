#include "phasar/io/psrfits_codec.hpp"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "io/fits_util.hpp"
#include "phasar/core/error.hpp"
#include "phasar/core/predictor.hpp"

namespace phasar::io {

namespace {

std::string to_upper_copy(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    return out;
}

PolState parse_pol_type(const std::string& pol_type, std::size_t npol) {
    const std::string p = to_upper_copy(pol_type);
    if (p == "STOKE" || p == "STOKES" || p == "IQUV") {
        return PolState::Stokes;
    }
    if (p == "INTEN" || p == "AA+BB" || p == "XX+YY" || p == "LL+RR") {
        return PolState::Intensity;
    }
    if (p == "AABB" || p == "XXYY" || p == "LLRR") {
        return PolState::PPQQ;
    }
    if (p == "INVAR") {
        return PolState::Invariant;
    }
    if (p == "AABBCRCI" || p == "XXYYCRCI" || p == "LLRRCRCI") {
        return PolState::Coherence;
    }
    if (npol == 1) {
        return PolState::Intensity;
    }
    if (npol == 2) {
        return PolState::PPQQ;
    }
    if (npol == 4) {
        return PolState::Coherence;
    }
    return PolState::Uncalibrated;
}

std::string pol_state_to_fits(PolState state, std::size_t npol) {
    switch (state) {
        case PolState::Stokes:    return "STOKE";
        case PolState::Intensity: return "AA+BB";
        case PolState::PPQQ:      return "AABB";
        case PolState::Invariant: return "INVAR";
        case PolState::Coherence:
        case PolState::Uncalibrated:
            if (npol == 1) return "AA+BB";
            if (npol == 2) return "AABB";
            return "AABBCRCI";
    }
    return "AABBCRCI";
}

FluxScale parse_flux_scale(const std::string& scale) {
    const std::string s = to_upper_copy(scale);
    if (s == "JANSKY")  return FluxScale::Jansky;
    if (s == "REFFLUX") return FluxScale::ReferenceFluxDensity;
    return FluxScale::Uncalibrated;
}

std::string flux_scale_to_fits(FluxScale scale) {
    switch (scale) {
        case FluxScale::Jansky:               return "Jansky";
        case FluxScale::ReferenceFluxDensity: return "RefFlux";
        case FluxScale::Uncalibrated:         return "FluxDen";
    }
    return "FluxDen";
}

void read_primary_hdu(fitsfile* fptr, Archive& arch) {
    using namespace detail;

    if (auto v = read_key_str(fptr, "SRC_NAME"))  arch.meta.source_name = *v;
    if (auto v = read_key_str(fptr, "TELESCOP"))  arch.meta.telescope   = *v;
    if (auto v = read_key_str(fptr, "OBSERVER"))  arch.meta.observer    = *v;
    if (auto v = read_key_str(fptr, "PROJID"))    arch.meta.project_id  = *v;
    if (auto v = read_key_str(fptr, "OBS_MODE"))  arch.meta.obs_mode    = *v;

    if (auto v = read_key_dbl(fptr, "OBSFREQ")) arch.meta.centre_freq_mhz = *v;
    if (auto v = read_key_dbl(fptr, "OBSBW"))   arch.meta.bandwidth_mhz   = *v;

    if (auto ra_s = read_key_str(fptr, "RA")) {
        if (auto ra = parse_hms_to_rad(*ra_s)) {
            arch.meta.ra_rad = *ra;
        }
    }
    if (auto dec_s = read_key_str(fptr, "DEC")) {
        if (auto dec = parse_dms_to_rad(*dec_s)) {
            arch.meta.dec_rad = *dec;
        }
    }

    const int64_t imjd = read_key_lng(fptr, "STT_IMJD").value_or(0);
    const int32_t smjd = static_cast<int32_t>(read_key_lng(fptr, "STT_SMJD").value_or(0));
    const double  offs = read_key_dbl(fptr, "STT_OFFS").value_or(0.0);
    arch.meta.start_epoch = MJD(imjd, smjd, offs);

    // Optional receiver metadata
    const auto fe_name  = read_key_str(fptr, "FRONTEND");
    const auto fd_poln  = read_key_str(fptr, "FD_POLN");
    const auto fd_hand  = read_key_lng(fptr, "FD_HAND");
    const auto fd_sang  = read_key_dbl(fptr, "FD_SANG");
    const auto fd_xyph  = read_key_dbl(fptr, "FD_XYPH");
    const auto fa_req   = read_key_dbl(fptr, "FA_REQ");
    const auto fd_mode  = read_key_str(fptr, "FD_MODE");
    if (fe_name || fd_poln || fd_hand || fd_sang || fd_xyph || fa_req || fd_mode) {
        ReceiverInfo rcvr;
        if (fe_name) rcvr.name = *fe_name;
        if (fd_poln && to_upper_copy(*fd_poln).rfind("CIRC", 0) == 0) {
            rcvr.basis = ReceiverInfo::Basis::Circular;
        } else {
            rcvr.basis = ReceiverInfo::Basis::Linear;
        }
        if (fd_hand) rcvr.hand       = static_cast<int>(*fd_hand);
        if (fd_sang) rcvr.symm_angle = (*fd_sang) * kDeg2Rad;
        if (fd_xyph) rcvr.xy_phase   = (*fd_xyph) * kDeg2Rad;
        if (fa_req)  rcvr.feed_angle = (*fa_req) * kDeg2Rad;
        if (fd_mode) rcvr.tracking_mode = *fd_mode;
        arch.meta.receiver = std::move(rcvr);
    }

    // Optional backend metadata
    const auto be_name  = read_key_str(fptr, "BACKEND");
    const auto be_cfg   = read_key_str(fptr, "BECONFIG");
    const auto be_phase = read_key_lng(fptr, "BE_PHASE");
    const auto be_dcc   = read_key_lng(fptr, "BE_DCC");
    const auto be_delay = read_key_dbl(fptr, "BE_DELAY");
    if (be_name || be_cfg || be_phase || be_dcc || be_delay) {
        BackendInfo be;
        if (be_name)  be.name        = *be_name;
        if (be_cfg)   be.config_file = *be_cfg;
        if (be_phase) be.phase       = static_cast<int>(*be_phase);
        if (be_dcc)   be.dcc         = static_cast<int>(*be_dcc);
        if (be_delay) be.delay       = *be_delay;
        arch.meta.backend = std::move(be);
    }

    if (auto chan_dm = read_key_dbl(fptr, "CHAN_DM")) {
        arch.state.dm = *chan_dm;
    }

    // Telescope ITRF coordinates (PSRFITS ANT_X/Y/Z are in metres).
    const auto ant_x = read_key_dbl(fptr, "ANT_X");
    const auto ant_y = read_key_dbl(fptr, "ANT_Y");
    const auto ant_z = read_key_dbl(fptr, "ANT_Z");
    if (ant_x && ant_y && ant_z) {
        arch.meta.antenna_xyz_km =
            std::array<double, 3>{*ant_x / 1000.0, *ant_y / 1000.0, *ant_z / 1000.0};
    }
}

void write_primary_hdu(fitsfile* fptr, const Archive& arch) {
    using namespace detail;

    int status = 0;
    fits_create_img(fptr, BYTE_IMG, 0, nullptr, &status);
    check_fits(status, "PRIMARY fits_create_img");

    write_key_str(fptr, "HDRVER",   "7.1",            "Header version");
    write_key_str(fptr, "FITSTYPE", "PSRFITS",        "FITS definition for pulsar data files");
    write_key_str(fptr, "DATE",     utc_timestamp_now(), "File creation date (UTC)");
    write_key_str(fptr, "OBSERVER", arch.meta.observer, "Observer name(s)");
    write_key_str(fptr, "PROJID",   arch.meta.project_id, "Project name");
    write_key_str(fptr, "TELESCOP", arch.meta.telescope, "Telescope name");
    if (arch.meta.antenna_xyz_km) {
        const auto& xyz = *arch.meta.antenna_xyz_km;
        write_key_dbl(fptr, "ANT_X", xyz[0] * 1000.0, "[m] Antenna ITRF X-coordinate");
        write_key_dbl(fptr, "ANT_Y", xyz[1] * 1000.0, "[m] Antenna ITRF Y-coordinate");
        write_key_dbl(fptr, "ANT_Z", xyz[2] * 1000.0, "[m] Antenna ITRF Z-coordinate");
    }

    if (arch.meta.receiver.has_value()) {
        const auto& r = *arch.meta.receiver;
        write_key_str(fptr, "FRONTEND", r.name, "Receiver ID");
        write_key_lng(fptr, "NRCVR",    2,      "Number of receiver polarisation channels");
        write_key_str(fptr, "FD_POLN",
                      r.basis == ReceiverInfo::Basis::Circular ? "CIRC" : "LIN",
                      "LIN or CIRC");
        write_key_lng(fptr, "FD_HAND",  r.hand, "Feed hand (+/- 1)");
        write_key_flt(fptr, "FD_SANG",  static_cast<float>(r.symm_angle * kRad2Deg),
                      "[deg] Feed symmetry angle");
        write_key_flt(fptr, "FD_XYPH",  static_cast<float>(r.xy_phase * kRad2Deg),
                      "[deg] Phase of A^* B for injected cal");
        write_key_str(fptr, "FD_MODE",  r.tracking_mode.empty() ? "FA" : r.tracking_mode,
                      "Feed track mode");
        write_key_flt(fptr, "FA_REQ",   static_cast<float>(r.feed_angle * kRad2Deg),
                      "[deg] Feed/Posn angle requested");
    } else {
        write_key_str(fptr, "FRONTEND", "", "Receiver ID");
        write_key_lng(fptr, "NRCVR",    2,  "Number of receiver polarisation channels");
        write_key_str(fptr, "FD_POLN",  "LIN", "LIN or CIRC");
        write_key_lng(fptr, "FD_HAND",  1,  "Feed hand (+/- 1)");
        write_key_flt(fptr, "FD_SANG",  0.0f, "[deg] Feed symmetry angle");
        write_key_flt(fptr, "FD_XYPH",  0.0f, "[deg] Phase of A^* B");
        write_key_str(fptr, "FD_MODE",  "FA", "Feed track mode");
        write_key_flt(fptr, "FA_REQ",   0.0f, "[deg] Feed/Posn angle requested");
    }

    if (arch.meta.backend.has_value()) {
        const auto& b = *arch.meta.backend;
        write_key_str(fptr, "BACKEND",  b.name,        "Backend ID");
        write_key_str(fptr, "BECONFIG", b.config_file, "Backend configuration file name");
        write_key_lng(fptr, "BE_PHASE", b.phase,       "BE cross-phase");
        write_key_lng(fptr, "BE_DCC",   b.dcc,         "BE downconversion conjugation");
        write_key_dbl(fptr, "BE_DELAY", b.delay,       "[s] Backend propagation delay");
    } else {
        write_key_str(fptr, "BACKEND",  "", "Backend ID");
        write_key_str(fptr, "BECONFIG", "", "Backend configuration file name");
        write_key_lng(fptr, "BE_PHASE", 0,  "BE cross-phase");
        write_key_lng(fptr, "BE_DCC",   0,  "BE downconversion conjugation");
        write_key_dbl(fptr, "BE_DELAY", 0.0, "[s] Backend propagation delay");
    }

    write_key_str(fptr, "OBS_MODE", arch.meta.obs_mode.empty() ? "PSR" : arch.meta.obs_mode,
                  "(PSR, CAL, SEARCH)");
    write_key_dbl(fptr, "OBSFREQ",  arch.meta.centre_freq_mhz, "[MHz] Centre frequency");
    write_key_dbl(fptr, "OBSBW",    arch.meta.bandwidth_mhz,   "[MHz] Bandwidth");
    write_key_lng(fptr, "OBSNCHAN", static_cast<long long>(arch.nchan()),
                  "Number of frequency channels");
    write_key_dbl(fptr, "CHAN_DM",  arch.state.dm, "[cm-3 pc] Online dedispersion DM");
    write_key_str(fptr, "SRC_NAME", arch.meta.source_name, "Source or scan ID");
    write_key_str(fptr, "COORD_MD", "J2000", "Coordinate mode");
    write_key_dbl(fptr, "EQUINOX",  2000.0,  "Equinox of coords");
    write_key_str(fptr, "RA",       format_rad_to_hms(arch.meta.ra_rad),  "Right ascension");
    write_key_str(fptr, "DEC",      format_rad_to_dms(arch.meta.dec_rad), "Declination");
    write_key_str(fptr, "TRK_MODE", "TRACK", "Track mode");
    write_key_str(fptr, "CAL_MODE", "OFF",   "Cal mode");

    MJD start = arch.meta.start_epoch;
    if (start.int_day == 0 && start.int_sec == 0 && start.frac_sec == 0.0 &&
        !arch.epochs.empty()) {
        start = arch.epochs.front();
    }
    start.normalize();
    write_key_lng(fptr, "STT_IMJD", start.int_day,  "Start MJD (UTC days)");
    write_key_lng(fptr, "STT_SMJD", start.int_sec,  "[s] Start time (sec past UTC 00h)");
    write_key_dbl(fptr, "STT_OFFS", start.frac_sec, "[s] Start time offset");
}

void read_subint_hdu(fitsfile* fptr, Archive& arch, const ReadOptions& opt) {
    using namespace detail;

    long total_rows = 0;
    int  status     = 0;
    fits_get_num_rows(fptr, &total_rows, &status);
    check_fits(status, "SUBINT fits_get_num_rows");

    const std::size_t nsub_total = static_cast<std::size_t>(std::max<long>(0, total_rows));
    const std::size_t npol  = static_cast<std::size_t>(read_key_lng(fptr, "NPOL").value_or(1));
    const std::size_t nchan = static_cast<std::size_t>(read_key_lng(fptr, "NCHAN").value_or(1));
    const std::size_t nbin  = static_cast<std::size_t>(read_key_lng(fptr, "NBIN").value_or(1));

    if (auto ep = read_key_str(fptr, "EPOCHS")) {
        arch.meta.epochs_convention = *ep;
    }
    if (auto pt = read_key_str(fptr, "POL_TYPE")) {
        arch.state.pol_state = parse_pol_type(*pt, npol);
    } else {
        arch.state.pol_state = parse_pol_type("", npol);
    }
    if (auto sc = read_key_str(fptr, "SCALE")) {
        arch.state.flux_scale = parse_flux_scale(*sc);
    }
    if (auto dm = read_key_dbl(fptr, "DM")) {
        arch.state.dm = *dm;
    }
    if (auto rm = read_key_dbl(fptr, "RM")) {
        arch.state.rm = *rm;
    }
    if (auto reffreq = read_key_dbl(fptr, "REFFREQ"); reffreq && *reffreq > 0.0) {
        arch.meta.centre_freq_mhz = *reffreq;
    }
    if (auto chan_bw = read_key_dbl(fptr, "CHAN_BW"); chan_bw && *chan_bw != 0.0 && nchan > 0) {
        arch.meta.bandwidth_mhz = (*chan_bw) * static_cast<double>(nchan);
    }
    const double tbin_hdr = read_key_dbl(fptr, "TBIN").value_or(0.0);

    // Apply optional subintegration slice
    const std::size_t row_begin = opt.subint_begin.value_or(0);
    if (row_begin > nsub_total) {
        PHASAR_THROW(OutOfRange, "subint_begin exceeds available SUBINT rows");
    }
    const std::size_t max_count = nsub_total - row_begin;
    const std::size_t nsub =
        opt.subint_count.has_value() ? std::min(*opt.subint_count, max_count) : max_count;

    if (opt.load_data) {
        arch.resize(nsub, npol, nchan, nbin);
    } else {
        arch.resize_header_only(nsub, npol, nchan, nbin);
    }

    const int col_tsub   = find_col_optional(fptr, "TSUBINT");
    const int col_offs   = find_col_optional(fptr, "OFFS_SUB");
    const int col_period = find_col_optional(fptr, "PERIOD");
    const int col_freq   = find_col_optional(fptr, "DAT_FREQ");
    const int col_wts    = find_col_optional(fptr, "DAT_WTS");

    // Optional pointing columns
    const int col_lst    = find_col_optional(fptr, "LST_SUB");
    const int col_ra     = find_col_optional(fptr, "RA_SUB");
    const int col_dec    = find_col_optional(fptr, "DEC_SUB");
    const int col_glon   = find_col_optional(fptr, "GLON_SUB");
    const int col_glat   = find_col_optional(fptr, "GLAT_SUB");
    const int col_fdang  = find_col_optional(fptr, "FD_ANG");
    const int col_posang = find_col_optional(fptr, "POS_ANG");
    const int col_parang = find_col_optional(fptr, "PAR_ANG");
    const int col_az     = find_col_optional(fptr, "TEL_AZ");
    const int col_zen    = find_col_optional(fptr, "TEL_ZEN");
    const int col_auxdm  = find_col_optional(fptr, "AUX_DM");
    const int col_auxrm  = find_col_optional(fptr, "AUX_RM");

    const bool has_pointing =
        (col_lst > 0 || col_ra > 0 || col_dec > 0 || col_parang > 0 || col_fdang > 0 ||
         col_posang > 0 || col_az > 0 || col_zen > 0 || col_auxdm > 0 || col_auxrm > 0);
    if (has_pointing) {
        SubintPointing pt;
        pt.resize(nsub);
        arch.meta.pointing = std::move(pt);
    }

    // Inspect DATA column type (TSHORT int16 scaled vs TFLOAT float32 unscaled)
    int col_data = 0;
    int col_scl  = 0;
    int col_offs_dat = 0;
    int data_typecode = TSHORT;
    if (opt.load_data && nsub > 0 && npol > 0 && nchan > 0 && nbin > 0) {
        col_data     = find_col_required(fptr, "DATA");
        col_scl      = find_col_optional(fptr, "DAT_SCL");
        col_offs_dat = find_col_optional(fptr, "DAT_OFFS");

        long repeat = 0, width = 0;
        fits_get_coltype(fptr, col_data, &data_typecode, &repeat, &width, &status);
        check_fits(status, "SUBINT fits_get_coltype(DATA)");
    }

    const std::size_t nprof_per_sub  = npol * nchan;
    const std::size_t nvals_per_sub  = nprof_per_sub * nbin;
    std::vector<float>   row_scl(opt.load_data ? nprof_per_sub : 0, 1.0f);
    std::vector<float>   row_offs(opt.load_data ? nprof_per_sub : 0, 0.0f);
    std::vector<int16_t> row_i16(
        (opt.load_data && data_typecode != TFLOAT) ? nvals_per_sub : 0);

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        const long row    = static_cast<long>(row_begin + isub + 1);
        int        anynul = 0;

        if (col_tsub > 0) {
            fits_read_col(fptr, TDOUBLE, col_tsub, row, 1, 1, nullptr,
                          &arch.durations_sec[isub], &anynul, &status);
            check_fits(status, "SUBINT read TSUBINT");
        }

        double offs_sub = 0.0;
        if (col_offs > 0) {
            fits_read_col(fptr, TDOUBLE, col_offs, row, 1, 1, nullptr,
                          &offs_sub, &anynul, &status);
            check_fits(status, "SUBINT read OFFS_SUB");
        }
        arch.epochs[isub] = arch.meta.start_epoch.add_seconds(offs_sub);

        if (col_period > 0) {
            fits_read_col(fptr, TDOUBLE, col_period, row, 1, 1, nullptr,
                          &arch.folding_periods[isub], &anynul, &status);
            check_fits(status, "SUBINT read PERIOD");
        } else if (tbin_hdr > 0.0 && nbin > 0) {
            arch.folding_periods[isub] = tbin_hdr * static_cast<double>(nbin);
        }

        if (col_freq > 0 && nchan > 0) {
            fits_read_col(fptr, TDOUBLE, col_freq, row, 1, static_cast<LONGLONG>(nchan), nullptr,
                          &arch.freqs_mhz[isub * nchan], &anynul, &status);
            check_fits(status, "SUBINT read DAT_FREQ");
        }

        if (col_wts > 0 && nchan > 0) {
            fits_read_col(fptr, TFLOAT, col_wts, row, 1, static_cast<LONGLONG>(nchan), nullptr,
                          &arch.weights[isub * nchan], &anynul, &status);
            check_fits(status, "SUBINT read DAT_WTS");
        }

        if (has_pointing) {
            auto& pt = *arch.meta.pointing;
            const auto rd_d = [&](int col, double& dst) {
                if (col > 0) {
                    fits_read_col(fptr, TDOUBLE, col, row, 1, 1, nullptr, &dst, &anynul, &status);
                    check_fits(status, "SUBINT read pointing double");
                }
            };
            const auto rd_f = [&](int col, float& dst) {
                if (col > 0) {
                    fits_read_col(fptr, TFLOAT, col, row, 1, 1, nullptr, &dst, &anynul, &status);
                    check_fits(status, "SUBINT read pointing float");
                }
            };
            rd_d(col_lst, pt.lst_sec[isub]);
            rd_d(col_ra, pt.ra_deg[isub]);
            rd_d(col_dec, pt.dec_deg[isub]);
            rd_d(col_glon, pt.glon_deg[isub]);
            rd_d(col_glat, pt.glat_deg[isub]);
            rd_f(col_fdang, pt.fd_ang_deg[isub]);
            rd_f(col_posang, pt.pos_ang_deg[isub]);
            rd_f(col_parang, pt.par_ang_deg[isub]);
            rd_f(col_az, pt.tel_az_deg[isub]);
            rd_f(col_zen, pt.tel_zen_deg[isub]);
            rd_d(col_auxdm, pt.aux_dm[isub]);
            rd_d(col_auxrm, pt.aux_rm[isub]);
        }

        if (opt.load_data && nvals_per_sub > 0) {
            float* dst_sub = arch.profile_ptr(isub, 0, 0);
            if (data_typecode == TFLOAT) {
                fits_read_col(fptr, TFLOAT, col_data, row, 1,
                              static_cast<LONGLONG>(nvals_per_sub), nullptr,
                              dst_sub, &anynul, &status);
                check_fits(status, "SUBINT read DATA(float32)");
            } else {
                if (col_scl > 0) {
                    fits_read_col(fptr, TFLOAT, col_scl, row, 1,
                                  static_cast<LONGLONG>(nprof_per_sub), nullptr,
                                  row_scl.data(), &anynul, &status);
                    check_fits(status, "SUBINT read DAT_SCL");
                } else {
                    std::fill(row_scl.begin(), row_scl.end(), 1.0f);
                }
                if (col_offs_dat > 0) {
                    fits_read_col(fptr, TFLOAT, col_offs_dat, row, 1,
                                  static_cast<LONGLONG>(nprof_per_sub), nullptr,
                                  row_offs.data(), &anynul, &status);
                    check_fits(status, "SUBINT read DAT_OFFS");
                } else {
                    std::fill(row_offs.begin(), row_offs.end(), 0.0f);
                }

                fits_read_col(fptr, TSHORT, col_data, row, 1,
                              static_cast<LONGLONG>(nvals_per_sub), nullptr,
                              row_i16.data(), &anynul, &status);
                check_fits(status, "SUBINT read DATA(int16)");

                // Zero-transpose unpack: PSRFITS TDIM=(NBIN,NCHAN,NPOL) == C [npol, nchan, nbin]
                for (std::size_t iprof = 0; iprof < nprof_per_sub; ++iprof) {
                    const float       scl   = row_scl[iprof];
                    const float       offs  = row_offs[iprof];
                    const int16_t*    src_p = row_i16.data() + iprof * nbin;
                    float*            dst_p = dst_sub + iprof * nbin;
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                        dst_p[ibin] = static_cast<float>(src_p[ibin]) * scl + offs;
                    }
                }
            }
        }
    }
}

void write_subint_hdu(fitsfile* fptr, const Archive& arch, const WriteOptions& opt) {
    using namespace detail;

    const std::size_t nsub  = arch.nsub();
    const std::size_t npol  = arch.npol();
    const std::size_t nchan = arch.nchan();
    const std::size_t nbin  = arch.nbin();

    const bool has_pointing = arch.meta.pointing.has_value();
    const bool has_predictor =
        (arch.meta.predictor_raw.has_value() && !arch.meta.predictor_raw->empty()) ||
        arch.extensions.has<PolycoExtension>();
    const bool write_period_col = !has_predictor;
    const bool write_int16      = (opt.storage == WriteOptions::StorageType::Int16Scaled);

    const std::string form_nchan_d  = std::to_string(nchan) + "D";
    const std::string form_nchan_e  = std::to_string(nchan) + "E";
    const std::string form_nprof_e  = std::to_string(npol * nchan) + "E";
    const std::string form_data     =
        std::to_string(npol * nchan * nbin) + (write_int16 ? "I" : "E");

    std::vector<std::string> col_names;
    std::vector<std::string> col_forms;
    std::vector<std::string> col_units;

    const auto add_col = [&](std::string name, std::string form, std::string unit) -> int {
        col_names.push_back(std::move(name));
        col_forms.push_back(std::move(form));
        col_units.push_back(std::move(unit));
        return static_cast<int>(col_names.size());
    };

    const int c_tsub = add_col("TSUBINT",  "1D", "s");
    const int c_offs = add_col("OFFS_SUB", "1D", "s");

    int c_lst = 0, c_ra = 0, c_dec = 0, c_glon = 0, c_glat = 0;
    int c_fdang = 0, c_posang = 0, c_parang = 0, c_az = 0, c_zen = 0;
    int c_auxdm = 0, c_auxrm = 0;
    if (has_pointing) {
        c_lst    = add_col("LST_SUB",  "1D", "s");
        c_ra     = add_col("RA_SUB",   "1D", "deg");
        c_dec    = add_col("DEC_SUB",  "1D", "deg");
        c_glon   = add_col("GLON_SUB", "1D", "deg");
        c_glat   = add_col("GLAT_SUB", "1D", "deg");
        c_fdang  = add_col("FD_ANG",   "1E", "deg");
        c_posang = add_col("POS_ANG",  "1E", "deg");
        c_parang = add_col("PAR_ANG",  "1E", "deg");
        c_az     = add_col("TEL_AZ",   "1E", "deg");
        c_zen    = add_col("TEL_ZEN",  "1E", "deg");
        c_auxdm  = add_col("AUX_DM",   "1D", "CM-3 PC");
        c_auxrm  = add_col("AUX_RM",   "1D", "RAD M-2");
    }

    int c_period = 0;
    if (write_period_col) {
        c_period = add_col("PERIOD", "1D", "s");
    }

    const int c_freq = add_col("DAT_FREQ", form_nchan_d, "MHz");
    const int c_wts  = add_col("DAT_WTS",  form_nchan_e, "");

    int c_dat_offs = 0, c_dat_scl = 0;
    if (write_int16) {
        c_dat_offs = add_col("DAT_OFFS", form_nprof_e, "");
        c_dat_scl  = add_col("DAT_SCL",  form_nprof_e, "");
    }
    const int c_data = add_col("DATA", form_data, "Jy");

    std::vector<char*> ttype_ptrs(col_names.size());
    std::vector<char*> tform_ptrs(col_forms.size());
    std::vector<char*> tunit_ptrs(col_units.size());
    for (std::size_t i = 0; i < col_names.size(); ++i) {
        ttype_ptrs[i] = const_cast<char*>(col_names[i].c_str());
        tform_ptrs[i] = const_cast<char*>(col_forms[i].c_str());
        tunit_ptrs[i] = const_cast<char*>(col_units[i].c_str());
    }

    int status = 0;
    fits_create_tbl(fptr, BINARY_TBL, static_cast<LONGLONG>(nsub),
                    static_cast<int>(col_names.size()),
                    ttype_ptrs.data(), tform_ptrs.data(), tunit_ptrs.data(),
                    "SUBINT", &status);
    check_fits(status, "fits_create_tbl(SUBINT)");

    // Set TDIM for DATA column: Fortran (NBIN, NCHAN, NPOL)
    long tdim_axes[3] = {
        static_cast<long>(nbin),
        static_cast<long>(nchan),
        static_cast<long>(npol),
    };
    fits_write_tdim(fptr, c_data, 3, tdim_axes, &status);
    check_fits(status, "SUBINT fits_write_tdim(DATA)");

    // Standard SUBINT header keywords
    const double chan_bw =
        (nchan > 0) ? (arch.meta.bandwidth_mhz / static_cast<double>(nchan)) : 0.0;
    const double tbin = (!arch.folding_periods.empty() && nbin > 0)
                            ? (arch.folding_periods[0] / static_cast<double>(nbin))
                            : 0.0;
    const double ref_freq = (arch.state.applied_dm_ref_mhz > 0.0)
                                ? arch.state.applied_dm_ref_mhz
                                : (arch.meta.centre_freq_mhz > 0.0
                                       ? arch.meta.centre_freq_mhz
                                       : arch.weighted_centre_freq_mhz());

    write_key_str(fptr, "EPOCHS",
                  arch.meta.epochs_convention.empty() ? "VALID" : arch.meta.epochs_convention,
                  "Epoch convention (VALID, MIDTIME, STT_MJD)");
    write_key_str(fptr, "INT_TYPE", "TIME", "Time axis");
    write_key_str(fptr, "INT_UNIT", "SEC",  "Unit of time axis");
    write_key_str(fptr, "SCALE",    flux_scale_to_fits(arch.state.flux_scale), "Intensity units");
    write_key_str(fptr, "POL_TYPE", pol_state_to_fits(arch.state.pol_state, npol),
                  "Polarisation identifier");
    write_key_lng(fptr, "NPOL",     static_cast<long long>(npol),  "Nr of polarisations");
    write_key_dbl(fptr, "TBIN",     tbin,                          "[s] Time per bin");
    write_key_lng(fptr, "NBIN",     static_cast<long long>(nbin),  "Nr of bins");
    write_key_lng(fptr, "NBIN_PRD", static_cast<long long>(nbin),  "Nr of bins/pulse period");
    write_key_dbl(fptr, "PHS_OFFS", 0.0,                           "Phase offset of bin 0");
    write_key_lng(fptr, "NBITS",    1,                             "Nr of bits/datum");
    write_key_dbl(fptr, "ZERO_OFF", 0.0,                           "Zero offset");
    write_key_lng(fptr, "SIGNINT",  0,                             "Signed ints flag");
    write_key_lng(fptr, "NSUBOFFS", 0,                             "Subint offset");
    write_key_lng(fptr, "NCHAN",    static_cast<long long>(nchan), "Number of channels");
    write_key_dbl(fptr, "CHAN_BW",  chan_bw,                       "[MHz] Channel width");
    write_key_dbl(fptr, "REFFREQ",  ref_freq,                      "[MHz] Reference frequency");
    write_key_dbl(fptr, "DM",       arch.state.dm,                 "[cm-3 pc] Dispersion measure");
    write_key_dbl(fptr, "RM",       arch.state.rm,                 "[rad m-2] Rotation measure");
    write_key_lng(fptr, "NCHNOFFS", 0,                             "Channel offset");
    write_key_lng(fptr, "NSBLK",    1,                             "Samples/row");
    write_key_lng(fptr, "NSTOT",    1,                             "Total samples");

    MJD ref_start = arch.meta.start_epoch;
    if (ref_start.int_day == 0 && ref_start.int_sec == 0 && ref_start.frac_sec == 0.0 &&
        !arch.epochs.empty()) {
        ref_start = arch.epochs.front();
    }

    const std::size_t    nprof_per_sub = npol * nchan;
    const std::size_t    nvals_per_sub = nprof_per_sub * nbin;
    std::vector<float>   row_offs(write_int16 ? nprof_per_sub : 0);
    std::vector<float>   row_scl(write_int16 ? nprof_per_sub : 0);
    std::vector<int16_t> row_i16(write_int16 ? nvals_per_sub : 0);

    // Match PSRCHIVE bug #440 safe int16 range: [-32751, 32750]
    constexpr double kI16Min = -32751.0;
    constexpr double kI16Max =  32750.0;
    constexpr double kI16Span = kI16Max - kI16Min;

    for (std::size_t isub = 0; isub < nsub; ++isub) {
        const long row = static_cast<long>(isub + 1);

        double tsub = arch.durations_sec[isub];
        fits_write_col(fptr, TDOUBLE, c_tsub, row, 1, 1, &tsub, &status);
        check_fits(status, "SUBINT write TSUBINT");

        double offs_sub = arch.epochs[isub].diff_seconds(ref_start);
        fits_write_col(fptr, TDOUBLE, c_offs, row, 1, 1, &offs_sub, &status);
        check_fits(status, "SUBINT write OFFS_SUB");

        if (has_pointing) {
            const auto& pt = *arch.meta.pointing;
            const auto wr_d = [&](int col, double v) {
                fits_write_col(fptr, TDOUBLE, col, row, 1, 1, &v, &status);
                check_fits(status, "SUBINT write pointing double");
            };
            const auto wr_f = [&](int col, float v) {
                fits_write_col(fptr, TFLOAT, col, row, 1, 1, &v, &status);
                check_fits(status, "SUBINT write pointing float");
            };
            wr_d(c_lst, pt.lst_sec[isub]);
            wr_d(c_ra, pt.ra_deg[isub]);
            wr_d(c_dec, pt.dec_deg[isub]);
            wr_d(c_glon, pt.glon_deg[isub]);
            wr_d(c_glat, pt.glat_deg[isub]);
            wr_f(c_fdang, pt.fd_ang_deg[isub]);
            wr_f(c_posang, pt.pos_ang_deg[isub]);
            wr_f(c_parang, pt.par_ang_deg[isub]);
            wr_f(c_az, pt.tel_az_deg[isub]);
            wr_f(c_zen, pt.tel_zen_deg[isub]);
            wr_d(c_auxdm, pt.aux_dm[isub]);
            wr_d(c_auxrm, pt.aux_rm[isub]);
        }

        if (write_period_col) {
            double period = arch.folding_periods[isub];
            fits_write_col(fptr, TDOUBLE, c_period, row, 1, 1, &period, &status);
            check_fits(status, "SUBINT write PERIOD");
        }

        if (nchan > 0) {
            fits_write_col(fptr, TDOUBLE, c_freq, row, 1, static_cast<LONGLONG>(nchan),
                           const_cast<double*>(&arch.freqs_mhz[isub * nchan]), &status);
            check_fits(status, "SUBINT write DAT_FREQ");

            fits_write_col(fptr, TFLOAT, c_wts, row, 1, static_cast<LONGLONG>(nchan),
                           const_cast<float*>(&arch.weights[isub * nchan]), &status);
            check_fits(status, "SUBINT write DAT_WTS");
        }

        if (nvals_per_sub > 0) {
            const float* src_sub = arch.profile_ptr(isub, 0, 0);
            if (!write_int16) {
                fits_write_col(fptr, TFLOAT, c_data, row, 1,
                               static_cast<LONGLONG>(nvals_per_sub),
                               const_cast<float*>(src_sub), &status);
                check_fits(status, "SUBINT write DATA(float32)");
            } else {
                for (std::size_t iprof = 0; iprof < nprof_per_sub; ++iprof) {
                    const float* prof = src_sub + iprof * nbin;
                    float        vmin = prof[0];
                    float        vmax = prof[0];
                    for (std::size_t ibin = 1; ibin < nbin; ++ibin) {
                        vmin = std::min(vmin, prof[ibin]);
                        vmax = std::max(vmax, prof[ibin]);
                    }

                    const double range = static_cast<double>(vmax) - static_cast<double>(vmin);
                    double       scl   = 1.0;
                    double       offs  = static_cast<double>(vmin);
                    if (range > 100.0 * static_cast<double>(FLT_MIN)) {
                        scl  = range / kI16Span;
                        offs = (static_cast<double>(vmin) * kI16Max -
                                static_cast<double>(vmax) * kI16Min) /
                               kI16Span;
                    }
                    row_offs[iprof] = static_cast<float>(offs);
                    row_scl[iprof]  = static_cast<float>(scl);

                    const double inv_scl = 1.0 / static_cast<double>(row_scl[iprof]);
                    const double o_f     = static_cast<double>(row_offs[iprof]);
                    int16_t*     dst_p   = row_i16.data() + iprof * nbin;
                    for (std::size_t ibin = 0; ibin < nbin; ++ibin) {
                        double q = std::round((static_cast<double>(prof[ibin]) - o_f) * inv_scl);
                        q = std::max<double>(q, static_cast<double>(INT16_MIN));
                        q = std::min<double>(q, static_cast<double>(INT16_MAX));
                        dst_p[ibin] = static_cast<int16_t>(q);
                    }
                }

                fits_write_col(fptr, TFLOAT, c_dat_offs, row, 1,
                               static_cast<LONGLONG>(nprof_per_sub), row_offs.data(), &status);
                check_fits(status, "SUBINT write DAT_OFFS");

                fits_write_col(fptr, TFLOAT, c_dat_scl, row, 1,
                               static_cast<LONGLONG>(nprof_per_sub), row_scl.data(), &status);
                check_fits(status, "SUBINT write DAT_SCL");

                fits_write_col(fptr, TSHORT, c_data, row, 1,
                               static_cast<LONGLONG>(nvals_per_sub), row_i16.data(), &status);
                check_fits(status, "SUBINT write DATA(int16)");
            }
        }
    }
}

} // namespace

PsrfitsCodec::PsrfitsCodec() : handlers_(detail::create_builtin_psrfits_handlers()) {}
PsrfitsCodec::~PsrfitsCodec() = default;
PsrfitsCodec::PsrfitsCodec(PsrfitsCodec&&) noexcept = default;
PsrfitsCodec& PsrfitsCodec::operator=(PsrfitsCodec&&) noexcept = default;

void PsrfitsCodec::register_hdu_handler(std::unique_ptr<FitsHduHandler> handler) {
    if (!handler) {
        PHASAR_THROW(InvalidArgument, "Cannot register null FitsHduHandler");
    }
    const std::string key = to_upper_copy(handler->extname());
    for (auto& existing : handlers_) {
        if (to_upper_copy(existing->extname()) == key) {
            PHASAR_LOG_DEBUG("io.psrfits", "Replacing HDU handler '{}'", key);
            existing = std::move(handler);
            return;
        }
    }
    PHASAR_LOG_DEBUG("io.psrfits", "Registered HDU handler '{}'", key);
    handlers_.push_back(std::move(handler));
}

std::vector<std::string_view> PsrfitsCodec::registered_hdu_names() const {
    std::vector<std::string_view> out;
    out.reserve(handlers_.size());
    for (const auto& h : handlers_) {
        out.push_back(h->extname());
    }
    return out;
}

bool PsrfitsCodec::can_read(const std::filesystem::path& path) const {
    int       status = 0;
    fitsfile* fptr   = nullptr;
    fits_open_file(&fptr, path.c_str(), READONLY, &status);
    if (status != 0 || fptr == nullptr) {
        fits_clear_errmsg();
        return false;
    }

    bool is_psrfits = false;
    if (auto ft = detail::read_key_str(fptr, "FITSTYPE")) {
        if (to_upper_copy(*ft) == "PSRFITS") {
            is_psrfits = true;
        }
    }
    if (!is_psrfits) {
        int st = 0;
        fits_movnam_hdu(fptr, BINARY_TBL, const_cast<char*>("SUBINT"), 0, &st);
        if (st == 0) {
            is_psrfits = true;
        } else {
            fits_clear_errmsg();
        }
    }

    int close_st = 0;
    fits_close_file(fptr, &close_st);
    return is_psrfits;
}

Archive PsrfitsCodec::read(const std::filesystem::path& path, const ReadOptions& opt) const {
    log::detail::ScopedTimer timer("io.psrfits", "read(" + path.string() + ")");
    timer.dismiss();

    auto file = detail::FitsFile::open_readonly(path.string());
    fitsfile* fptr = file.get();

    Archive arch;
    read_primary_hdu(fptr, arch);

    int nhdus  = 0;
    int status = 0;
    fits_get_num_hdus(fptr, &nhdus, &status);
    detail::check_fits(status, "fits_get_num_hdus");

    // Pass 1: Read SUBINT first so archive dimensions and nominal DM/RM are known
    int subint_hdu = 0;
    for (int ihdu = 2; ihdu <= nhdus; ++ihdu) {
        int hdutype = 0;
        fits_movabs_hdu(fptr, ihdu, &hdutype, &status);
        detail::check_fits(status, "fits_movabs_hdu");
        const auto extname = detail::read_key_str(fptr, "EXTNAME").value_or("");
        if (to_upper_copy(extname) == "SUBINT") {
            subint_hdu = ihdu;
            read_subint_hdu(fptr, arch, opt);
            break;
        }
    }
    if (subint_hdu == 0) {
        PHASAR_THROW(FitsError, "PSRFITS file missing SUBINT HDU: {}", path.string());
    }

    // Pass 2: Dispatch registered HDU handlers and optionally preserve unknown HDUs
    std::vector<RawFitsHdu> preserved_raw;
    for (int ihdu = 2; ihdu <= nhdus; ++ihdu) {
        if (ihdu == subint_hdu) {
            continue;
        }
        int hdutype = 0;
        fits_movabs_hdu(fptr, ihdu, &hdutype, &status);
        detail::check_fits(status, "fits_movabs_hdu");
        const std::string extname = detail::read_key_str(fptr, "EXTNAME").value_or("");
        const std::string upper   = to_upper_copy(extname);

        bool handled = false;
        for (const auto& h : handlers_) {
            if (to_upper_copy(h->extname()) == upper) {
                FitsContext ctx{fptr};
                h->read(ctx, arch);
                handled = true;
                break;
            }
        }

        if (!handled && opt.preserve_unknown_hdus) {
            preserved_raw.push_back(detail::copy_current_hdu_to_raw(fptr, extname));
            PHASAR_LOG_DEBUG("io.psrfits", "Preserved unknown FITS HDU '{}'", extname);
        } else if (!handled) {
            PHASAR_LOG_DEBUG("io.psrfits", "Skipped unregistered FITS HDU '{}'", extname);
        }
    }

    if (!preserved_raw.empty()) {
        auto& raw_ext = arch.extensions.emplace<RawFitsHduExtension>();
        raw_ext.hdus  = std::move(preserved_raw);
    }

    PHASAR_LOG_INFO("io.psrfits",
                    "Loaded {}: shape=({}, {}, {}, {}) freq={:.2f}MHz bw={:.2f}MHz data={} ({:.1f} ms)",
                    path.filename().string(), arch.nsub(), arch.npol(), arch.nchan(), arch.nbin(),
                    arch.meta.centre_freq_mhz, arch.meta.bandwidth_mhz,
                    opt.load_data ? "full" : "header", timer.elapsed_ms());
    return arch;
}

void PsrfitsCodec::write(const Archive& arch, const std::filesystem::path& path,
                         const WriteOptions& opt) const {
    log::detail::ScopedTimer timer("io.psrfits", "write(" + path.string() + ")");
    timer.dismiss();

    arch.validate();

    if (!opt.overwrite && std::filesystem::exists(path)) {
        PHASAR_THROW(IoError, "Output file already exists (pass overwrite=true): {}", path.string());
    }

    auto file = detail::FitsFile::create(path.string(), opt.overwrite);
    fitsfile* fptr = file.get();

    write_primary_hdu(fptr, arch);

    // Write registered metadata/history/ephemeris HDUs before SUBINT
    FitsContext ctx{fptr};
    for (const auto& h : handlers_) {
        if (h->can_write(arch)) {
            h->write(ctx, arch);
        }
    }

    write_subint_hdu(fptr, arch, opt);

    // Append any preserved unknown HDUs verbatim
    if (opt.write_unknown_hdus) {
        if (const auto* raw_ext = arch.extensions.get<RawFitsHduExtension>()) {
            for (const auto& raw : raw_ext->hdus) {
                detail::append_raw_hdu(fptr, raw);
                PHASAR_LOG_DEBUG("io.psrfits", "Wrote preserved unknown FITS HDU '{}'",
                                 raw.extname);
            }
        }
    }

    file.close();

    PHASAR_LOG_INFO("io.psrfits",
                    "Saved {}: shape=({}, {}, {}, {}) storage={} ({:.1f} ms)",
                    path.filename().string(), arch.nsub(), arch.npol(), arch.nchan(), arch.nbin(),
                    opt.storage == WriteOptions::StorageType::Int16Scaled ? "int16" : "float32",
                    timer.elapsed_ms());
}

} // namespace phasar::io
