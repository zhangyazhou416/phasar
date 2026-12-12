#include "io/fits_util.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/predictor.hpp"
#include "phasar/io/fits_hdu_handler.hpp"

namespace phasar::io::detail {

namespace {

std::string pol_state_to_fits_str(PolState s, std::size_t npol) {
    switch (s) {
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

std::string flux_scale_to_fits_str(FluxScale s) {
    switch (s) {
        case FluxScale::Uncalibrated:         return "FluxDen";
        case FluxScale::ReferenceFluxDensity: return "RefFlux";
        case FluxScale::Jansky:               return "Jansky";
    }
    return "FluxDen";
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream       iss(text);
    std::string              line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(std::move(line));
    }
    return lines;
}

std::string read_str_cell(fitsfile* fptr, int col, long row, std::size_t max_len = 512) {
    if (col <= 0) {
        return {};
    }
    std::vector<char> buf(max_len + 1, '\0');
    char*             ptr     = buf.data();
    int               anynul  = 0;
    int               status  = 0;
    fits_read_col_str(fptr, col, row, 1, 1, nullptr, &ptr, &anynul, &status);
    check_fits(status, "fits_read_col_str");
    return trim_fits_string(buf.data());
}

void write_str_cell(fitsfile* fptr, int col, long row, const std::string& val,
                    std::size_t max_len) {
    std::string truncated = (val.size() > max_len) ? val.substr(0, max_len) : val;
    char*       ptr       = const_cast<char*>(truncated.c_str());
    int         status    = 0;
    fits_write_col_str(fptr, col, row, 1, 1, &ptr, &status);
    check_fits(status, "fits_write_col_str");
}

template <typename T>
T read_scalar_cell(fitsfile* fptr, int col, long row, int datatype, T fallback) {
    if (col <= 0) {
        return fallback;
    }
    T   val    = fallback;
    int anynul = 0;
    int status = 0;
    fits_read_col(fptr, datatype, col, row, 1, 1, nullptr, &val, &anynul, &status);
    if (status != 0) {
        return fallback;
    }
    return val;
}

template <typename T>
void write_scalar_cell(fitsfile* fptr, int col, long row, int datatype, T val) {
    int status = 0;
    fits_write_col(fptr, datatype, col, row, 1, 1, &val, &status);
    check_fits(status, "fits_write_col(scalar)");
}

// ---------------------------------------------------------------------------
// 1. HISTORY HDU Handler
// ---------------------------------------------------------------------------
class HistoryHduHandler final : public FitsHduHandler {
public:
    std::string_view extname() const noexcept override { return "HISTORY"; }

    void read(FitsContext& ctx, Archive& arch) const override {
        fitsfile* fptr   = ctx.fptr;
        long      nrows  = 0;
        int       status = 0;
        fits_get_num_rows(fptr, &nrows, &status);
        check_fits(status, "HISTORY fits_get_num_rows");

        const int col_date   = find_col_optional(fptr, "DATE_PRO");
        const int col_cmd    = find_col_optional(fptr, "PROC_CMD");
        const int col_dedisp = find_col_optional(fptr, "DEDISP");
        const int col_rmcorr = find_col_optional(fptr, "RM_CORR");
        const int col_prcorr = find_col_optional(fptr, "PR_CORR");
        const int col_fdcorr = find_col_optional(fptr, "FD_CORR");
        const int col_dm     = find_col_optional(fptr, "DM");
        const int col_rm     = find_col_optional(fptr, "RM");
        const int col_ref    = find_col_optional(fptr, "REF_FREQ");
        const int col_ctr    = find_col_optional(fptr, "CTR_FREQ");
        const int col_tbin   = find_col_optional(fptr, "TBIN");

        arch.history.clear();
        arch.history.reserve(static_cast<std::size_t>(nrows));

        for (long r = 1; r <= nrows; ++r) {
            HistoryEntry e;
            e.timestamp_utc = read_str_cell(fptr, col_date, r, 64);
            e.command       = read_str_cell(fptr, col_cmd, r, 512);
            e.params_json   = "{}";
            arch.history.push_back(std::move(e));
        }

        if (nrows > 0) {
            const long last = nrows;
            const int  dedisp  = read_scalar_cell<int>(fptr, col_dedisp, last, TINT, 0);
            const int  rm_corr = read_scalar_cell<int>(fptr, col_rmcorr, last, TINT, 0);
            const int  pr_corr = read_scalar_cell<int>(fptr, col_prcorr, last, TINT, 0);
            const int  fd_corr = read_scalar_cell<int>(fptr, col_fdcorr, last, TINT, 0);
            const double dm    = read_scalar_cell<double>(fptr, col_dm, last, TDOUBLE, arch.state.dm);
            const double rm    = read_scalar_cell<double>(fptr, col_rm, last, TDOUBLE, arch.state.rm);
            double ref_f       = read_scalar_cell<double>(fptr, col_ref, last, TDOUBLE, 0.0);
            if (ref_f <= 0.0) {
                ref_f = read_scalar_cell<double>(fptr, col_ctr, last, TDOUBLE,
                                                 arch.meta.centre_freq_mhz);
            }

            arch.state.dedispersed       = (dedisp != 0);
            arch.state.faraday_corrected = (rm_corr != 0);
            arch.state.poln_calibrated   = (pr_corr != 0 && fd_corr != 0);
            if (dm != 0.0 && arch.state.dm == 0.0) {
                arch.state.dm = dm;
            }
            if (rm != 0.0 && arch.state.rm == 0.0) {
                arch.state.rm = rm;
            }
            if (arch.state.dedispersed) {
                arch.state.applied_dm         = (dm != 0.0) ? dm : arch.state.dm;
                arch.state.applied_dm_ref_mhz = ref_f;
            }
            if (arch.state.faraday_corrected) {
                arch.state.applied_rm         = (rm != 0.0) ? rm : arch.state.rm;
                arch.state.applied_rm_ref_mhz = ref_f;
            }

            // Fallback folding period from HISTORY.TBIN if SUBINT lacked PERIOD and TBIN
            const double hist_tbin = read_scalar_cell<double>(fptr, col_tbin, last, TDOUBLE, 0.0);
            if (hist_tbin > 0.0 && arch.nbin() > 0) {
                const double hist_period = hist_tbin * static_cast<double>(arch.nbin());
                for (double& p : arch.folding_periods) {
                    if (p <= 0.0) {
                        p = hist_period;
                    }
                }
            }
        }

        PHASAR_LOG_DEBUG("io.psrfits", "Read HISTORY HDU ({} rows, dedisp={}, rm_corr={})",
                         nrows, arch.state.dedispersed, arch.state.faraday_corrected);
    }

    bool can_write(const Archive&) const override {
        return true; // Always write HISTORY so PSRCHIVE tools read DEDISP/RM_CORR cleanly
    }

    void write(FitsContext& ctx, const Archive& arch) const override {
        fitsfile* fptr = ctx.fptr;

        // Standard PSRFITS 7.1 HISTORY table schema
        const char* ttype[] = {
            "DATE_PRO", "PROC_CMD", "SCALE",    "POL_TYPE", "NSUB",     "NPOL",
            "NBIN",     "NBIN_PRD", "TBIN",     "CTR_FREQ", "NCHAN",    "CHAN_BW",
            "REF_FREQ", "DM",       "RM",       "PR_CORR",  "FD_CORR",  "BE_CORR",
            "RM_CORR",  "DEDISP",   "DDS_MTHD", "SC_MTHD",  "CAL_MTHD", "CAL_FILE",
            "RFI_MTHD", "RM_MODEL", "AUX_RM_C", "DM_MODEL", "AUX_DM_C"
        };
        const char* tform[] = {
            "24A",  "256A", "8A",  "8A",  "1J",  "1I",  "1I",  "1I",  "1D",  "1D",
            "1J",   "1D",   "1D",  "1D",  "1D",  "1I",  "1I",  "1I",  "1I",  "1I",
            "32A",  "32A",  "32A", "256A","32A", "32A", "1I",  "32A", "1I"
        };
        const char* tunit[] = {
            "", "", "", "", "", "", "", "", "s", "MHz",
            "", "MHz", "MHz", "CM-3 PC", "RAD M-2", "", "", "", "", "",
            "", "", "", "", "", "", "", "", ""
        };
        constexpr int kNumCols = static_cast<int>(sizeof(ttype) / sizeof(ttype[0]));

        int status = 0;
        fits_create_tbl(fptr, BINARY_TBL, 0, kNumCols, const_cast<char**>(ttype),
                        const_cast<char**>(tform), const_cast<char**>(tunit), "HISTORY", &status);
        check_fits(status, "fits_create_tbl(HISTORY)");

        std::vector<HistoryEntry> rows = arch.history;
        if (rows.empty()) {
            rows.push_back(HistoryEntry{utc_timestamp_now(), "phasar", "{}"});
        }

        const std::string scale_str = flux_scale_to_fits_str(arch.state.flux_scale);
        const std::string pol_str   = pol_state_to_fits_str(arch.state.pol_state, arch.npol());
        const double      ctr_freq  = (arch.meta.centre_freq_mhz > 0.0)
                                          ? arch.meta.centre_freq_mhz
                                          : arch.weighted_centre_freq_mhz();
        const double      chan_bw =
            (arch.nchan() > 0) ? (arch.meta.bandwidth_mhz / static_cast<double>(arch.nchan())) : 0.0;
        const double tbin = (!arch.folding_periods.empty() && arch.nbin() > 0)
                                ? (arch.folding_periods[0] / static_cast<double>(arch.nbin()))
                                : 0.0;
        const double ref_freq =
            (arch.state.applied_dm_ref_mhz > 0.0) ? arch.state.applied_dm_ref_mhz : ctr_freq;

        for (std::size_t i = 0; i < rows.size(); ++i) {
            const long r = static_cast<long>(i + 1);
            write_str_cell(fptr, 1, r, rows[i].timestamp_utc, 24);
            write_str_cell(fptr, 2, r, rows[i].command, 256);
            write_str_cell(fptr, 3, r, scale_str, 8);
            write_str_cell(fptr, 4, r, pol_str, 8);
            write_scalar_cell<int32_t>(fptr, 5, r, TINT32BIT, static_cast<int32_t>(arch.nsub()));
            write_scalar_cell<int16_t>(fptr, 6, r, TSHORT, static_cast<int16_t>(arch.npol()));
            write_scalar_cell<int16_t>(fptr, 7, r, TSHORT, static_cast<int16_t>(arch.nbin()));
            write_scalar_cell<int16_t>(fptr, 8, r, TSHORT, static_cast<int16_t>(arch.nbin()));
            write_scalar_cell<double>(fptr, 9, r, TDOUBLE, tbin);
            write_scalar_cell<double>(fptr, 10, r, TDOUBLE, ctr_freq);
            write_scalar_cell<int32_t>(fptr, 11, r, TINT32BIT, static_cast<int32_t>(arch.nchan()));
            write_scalar_cell<double>(fptr, 12, r, TDOUBLE, chan_bw);
            write_scalar_cell<double>(fptr, 13, r, TDOUBLE, ref_freq);
            write_scalar_cell<double>(fptr, 14, r, TDOUBLE, arch.state.dm);
            write_scalar_cell<double>(fptr, 15, r, TDOUBLE, arch.state.rm);
            const int16_t cal_flag = arch.state.poln_calibrated ? 1 : 0;
            write_scalar_cell<int16_t>(fptr, 16, r, TSHORT, cal_flag);
            write_scalar_cell<int16_t>(fptr, 17, r, TSHORT, cal_flag);
            write_scalar_cell<int16_t>(fptr, 18, r, TSHORT, cal_flag);
            write_scalar_cell<int16_t>(fptr, 19, r, TSHORT,
                                       arch.state.faraday_corrected ? 1 : 0);
            write_scalar_cell<int16_t>(fptr, 20, r, TSHORT, arch.state.dedispersed ? 1 : 0);
            write_str_cell(fptr, 21, r, "UNSET", 32);
            write_str_cell(fptr, 22, r, "NONE", 32);
            write_str_cell(fptr, 23, r, "NONE", 32);
            write_str_cell(fptr, 24, r, "NONE", 256);
            write_str_cell(fptr, 25, r, "NONE", 32);
            write_str_cell(fptr, 26, r, "NONE", 32);
            write_scalar_cell<int16_t>(fptr, 27, r, TSHORT, 0);
            write_str_cell(fptr, 28, r, "NONE", 32);
            write_scalar_cell<int16_t>(fptr, 29, r, TSHORT, 0);
        }
    }
};

// ---------------------------------------------------------------------------
// 2. Line-oriented text HDU base (PSRPARAM / T2PREDICT)
// ---------------------------------------------------------------------------
class TextTableHduHandler final : public FitsHduHandler {
public:
    TextTableHduHandler(std::string ext, std::string col,
                        std::optional<std::string> ObsMetadata::*member)
        : ext_(std::move(ext)), col_(std::move(col)), member_(member) {}

    std::string_view extname() const noexcept override { return ext_; }

    void read(FitsContext& ctx, Archive& arch) const override {
        fitsfile* fptr   = ctx.fptr;
        long      nrows  = 0;
        int       status = 0;
        fits_get_num_rows(fptr, &nrows, &status);
        check_fits(status, ext_ + " fits_get_num_rows");

        const int col = find_col_optional(fptr, col_.c_str());
        if (col <= 0) {
            return;
        }
        std::string text;
        for (long r = 1; r <= nrows; ++r) {
            text += read_str_cell(fptr, col, r, 256);
            text.push_back('\n');
        }
        arch.meta.*member_ = std::move(text);
        PHASAR_LOG_DEBUG("io.psrfits", "Read {} HDU ({} lines)", ext_, nrows);
    }

    bool can_write(const Archive& arch) const override {
        return (arch.meta.*member_).has_value() && !(arch.meta.*member_)->empty();
    }

    void write(FitsContext& ctx, const Archive& arch) const override {
        const auto& opt_text = arch.meta.*member_;
        if (!opt_text.has_value() || opt_text->empty()) {
            return;
        }
        char* ttype[] = {const_cast<char*>(col_.c_str())};
        char* tform[] = {const_cast<char*>("128A")};
        char* tunit[] = {const_cast<char*>("")};

        int status = 0;
        fits_create_tbl(ctx.fptr, BINARY_TBL, 0, 1, ttype, tform, tunit, ext_.c_str(), &status);
        check_fits(status, "fits_create_tbl(" + ext_ + ")");

        const auto lines = split_lines(*opt_text);
        for (std::size_t i = 0; i < lines.size(); ++i) {
            write_str_cell(ctx.fptr, 1, static_cast<long>(i + 1), lines[i], 128);
        }
    }

private:
    std::string                ext_;
    std::string                col_;
    std::optional<std::string> ObsMetadata::*member_;
};

// ---------------------------------------------------------------------------
// 3. POLYCO HDU Handler
// ---------------------------------------------------------------------------
class PolycoHduHandler final : public FitsHduHandler {
public:
    std::string_view extname() const noexcept override { return "POLYCO"; }

    void read(FitsContext& ctx, Archive& arch) const override {
        fitsfile* fptr   = ctx.fptr;
        long      nrows  = 0;
        int       status = 0;
        fits_get_num_rows(fptr, &nrows, &status);
        check_fits(status, "POLYCO fits_get_num_rows");
        if (nrows <= 0) {
            return;
        }

        const int c_date  = find_col_optional(fptr, "DATE_PRO");
        const int c_ver   = find_col_optional(fptr, "POLYVER");
        const int c_nspan = find_col_optional(fptr, "NSPAN");
        const int c_ncoef = find_col_optional(fptr, "NCOEF");
        const int c_npblk = find_col_optional(fptr, "NPBLK");
        const int c_nsite = find_col_optional(fptr, "NSITE");
        const int c_rfreq = find_col_optional(fptr, "REF_FREQ");
        const int c_pphs  = find_col_optional(fptr, "PRED_PHS");
        const int c_rmjd  = find_col_optional(fptr, "REF_MJD");
        const int c_rphs  = find_col_optional(fptr, "REF_PHS");
        const int c_rf0   = find_col_optional(fptr, "REF_F0");
        const int c_err   = find_col_optional(fptr, "LGFITERR");
        const int c_coeff = find_col_optional(fptr, "COEFF");

        auto& ext = arch.extensions.emplace<PolycoExtension>();
        ext.rows.reserve(static_cast<std::size_t>(nrows));

        for (long r = 1; r <= nrows; ++r) {
            PolycoRow row;
            row.date_pro = read_str_cell(fptr, c_date, r, 32);
            row.polyver  = read_str_cell(fptr, c_ver, r, 32);
            row.nspan    = read_scalar_cell<int16_t>(fptr, c_nspan, r, TSHORT, 0);
            row.ncoef    = read_scalar_cell<int16_t>(fptr, c_ncoef, r, TSHORT, 0);
            row.npblk    = read_scalar_cell<int16_t>(fptr, c_npblk, r, TSHORT, 0);
            row.nsite    = read_str_cell(fptr, c_nsite, r, 16);
            row.ref_freq = read_scalar_cell<double>(fptr, c_rfreq, r, TDOUBLE, 0.0);
            row.pred_phs = read_scalar_cell<double>(fptr, c_pphs, r, TDOUBLE, 0.0);
            row.ref_mjd  = read_scalar_cell<double>(fptr, c_rmjd, r, TDOUBLE, 0.0);
            row.ref_phs  = read_scalar_cell<double>(fptr, c_rphs, r, TDOUBLE, 0.0);
            row.ref_f0   = read_scalar_cell<double>(fptr, c_rf0, r, TDOUBLE, 0.0);
            row.lgfiterr = read_scalar_cell<double>(fptr, c_err, r, TDOUBLE, 0.0);

            if (c_coeff > 0) {
                int  typecode = 0;
                long repeat   = 0;
                long width    = 0;
                int  st       = 0;
                fits_get_coltype(fptr, c_coeff, &typecode, &repeat, &width, &st);
                const long nread = std::min<long>(repeat, 15);
                if (st == 0 && nread > 0) {
                    int anynul = 0;
                    fits_read_col(fptr, TDOUBLE, c_coeff, r, 1, nread, nullptr, row.coeff.data(),
                                  &anynul, &st);
                    check_fits(st, "POLYCO fits_read_col(COEFF)");
                }
            }
            ext.rows.push_back(std::move(row));
        }

        PHASAR_LOG_DEBUG("io.psrfits", "Read POLYCO HDU ({} blocks)", nrows);
    }

    bool can_write(const Archive& arch) const override {
        const auto* ext = arch.extensions.get<PolycoExtension>();
        return ext != nullptr && !ext->rows.empty();
    }

    void write(FitsContext& ctx, const Archive& arch) const override {
        const auto* ext = arch.extensions.get<PolycoExtension>();
        if (ext == nullptr || ext->rows.empty()) {
            return;
        }
        const char* ttype[] = {
            "DATE_PRO", "POLYVER", "NSPAN",   "NCOEF",   "NPBLK",  "NSITE",   "REF_FREQ",
            "PRED_PHS", "REF_MJD", "REF_PHS", "REF_F0",  "LGFITERR", "COEFF"
        };
        const char* tform[] = {
            "24A", "16A", "1I", "1I", "1I", "8A", "1D", "1D", "1D", "1D", "1D", "1D", "15D"
        };
        const char* tunit[] = {"", "", "", "", "", "", "MHz", "", "", "", "Hz", "", ""};
        constexpr int kNumCols = static_cast<int>(sizeof(ttype) / sizeof(ttype[0]));

        int status = 0;
        fits_create_tbl(ctx.fptr, BINARY_TBL, 0, kNumCols, const_cast<char**>(ttype),
                        const_cast<char**>(tform), const_cast<char**>(tunit), "POLYCO", &status);
        check_fits(status, "fits_create_tbl(POLYCO)");

        for (std::size_t i = 0; i < ext->rows.size(); ++i) {
            const long r   = static_cast<long>(i + 1);
            const auto& rw = ext->rows[i];
            write_str_cell(ctx.fptr, 1, r, rw.date_pro, 24);
            write_str_cell(ctx.fptr, 2, r, rw.polyver, 16);
            write_scalar_cell<int16_t>(ctx.fptr, 3, r, TSHORT, rw.nspan);
            write_scalar_cell<int16_t>(ctx.fptr, 4, r, TSHORT, rw.ncoef);
            write_scalar_cell<int16_t>(ctx.fptr, 5, r, TSHORT, rw.npblk);
            write_str_cell(ctx.fptr, 6, r, rw.nsite, 8);
            write_scalar_cell<double>(ctx.fptr, 7, r, TDOUBLE, rw.ref_freq);
            write_scalar_cell<double>(ctx.fptr, 8, r, TDOUBLE, rw.pred_phs);
            write_scalar_cell<double>(ctx.fptr, 9, r, TDOUBLE, rw.ref_mjd);
            write_scalar_cell<double>(ctx.fptr, 10, r, TDOUBLE, rw.ref_phs);
            write_scalar_cell<double>(ctx.fptr, 11, r, TDOUBLE, rw.ref_f0);
            write_scalar_cell<double>(ctx.fptr, 12, r, TDOUBLE, rw.lgfiterr);
            int st = 0;
            fits_write_col(ctx.fptr, TDOUBLE, 13, r, 1, 15,
                           const_cast<double*>(rw.coeff.data()), &st);
            check_fits(st, "POLYCO fits_write_col(COEFF)");
        }
    }
};

struct MallocGuard {
    void* ptr = nullptr;
    ~MallocGuard() noexcept { std::free(ptr); }
};

} // namespace

std::vector<std::unique_ptr<FitsHduHandler>> create_builtin_psrfits_handlers() {
    std::vector<std::unique_ptr<FitsHduHandler>> out;
    out.push_back(std::make_unique<HistoryHduHandler>());
    out.push_back(std::make_unique<TextTableHduHandler>(
        "PSRPARAM", "PARAM", &ObsMetadata::ephemeris_par));
    out.push_back(std::make_unique<TextTableHduHandler>(
        "T2PREDICT", "PREDICT", &ObsMetadata::predictor_raw));
    out.push_back(std::make_unique<PolycoHduHandler>());
    return out;
}

RawFitsHdu copy_current_hdu_to_raw(fitsfile* src, const std::string& extname) {
    MallocGuard mem;
    std::size_t mem_size = 2880;
    mem.ptr              = std::malloc(mem_size);
    if (mem.ptr == nullptr) {
        throw Error(ErrorCode::IoError, "Out of memory allocating CFITSIO memfile buffer");
    }

    fitsfile* mem_fptr = nullptr;
    int       status   = 0;
    fits_create_memfile(&mem_fptr, &mem.ptr, &mem_size, 2880, std::realloc, &status);
    check_fits(status, "fits_create_memfile(" + extname + ")");

    // Close mem_fptr safely even if copy throws
    struct Closer {
        fitsfile* f = nullptr;
        ~Closer() noexcept {
            if (f != nullptr) {
                int st = 0;
                fits_close_file(f, &st);
            }
        }
    } closer{mem_fptr};

    fits_create_img(mem_fptr, BYTE_IMG, 0, nullptr, &status);
    check_fits(status, "memfile fits_create_img");

    fits_copy_hdu(src, mem_fptr, 0, &status);
    check_fits(status, "fits_copy_hdu(" + extname + ")");

    // Explicit close flushes final FITS block into mem.ptr and updates mem_size
    fits_close_file(mem_fptr, &status);
    closer.f = nullptr;
    check_fits(status, "memfile fits_close_file");

    RawFitsHdu raw;
    raw.extname = extname;
    raw.fits_bytes.resize(mem_size);
    std::memcpy(raw.fits_bytes.data(), mem.ptr, mem_size);
    return raw;
}

void append_raw_hdu(fitsfile* dst, const RawFitsHdu& raw) {
    if (raw.fits_bytes.empty()) {
        return;
    }
    void*       buf_ptr  = const_cast<std::uint8_t*>(raw.fits_bytes.data());
    std::size_t buf_size = raw.fits_bytes.size();
    fitsfile*   mem_fptr = nullptr;
    int         status   = 0;
    fits_open_memfile(&mem_fptr, "raw_hdu", READONLY, &buf_ptr, &buf_size, 0, nullptr, &status);
    check_fits(status, "fits_open_memfile(" + raw.extname + ")");

    struct Closer {
        fitsfile* f = nullptr;
        ~Closer() noexcept {
            if (f != nullptr) {
                int st = 0;
                fits_close_file(f, &st);
            }
        }
    } closer{mem_fptr};

    int hdutype = 0;
    fits_movabs_hdu(mem_fptr, 2, &hdutype, &status);
    check_fits(status, "raw HDU fits_movabs_hdu(2)");

    fits_copy_hdu(mem_fptr, dst, 0, &status);
    check_fits(status, "append_raw_hdu fits_copy_hdu(" + raw.extname + ")");
}

} // namespace phasar::io::detail
