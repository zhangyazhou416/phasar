#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "phasar/core/mjd.hpp"

namespace phasar {

struct ReceiverInfo {
    enum class Basis { Linear, Circular };

    std::string name;
    Basis       basis         = Basis::Linear;
    int         hand          = 1;     // FD_HAND: +1 or -1
    double      symm_angle    = 0.0;   // FD_SANG (rad)
    double      xy_phase      = 0.0;   // FD_XYPH (rad)
    double      feed_angle    = 0.0;   // FA_REQ (rad)
    std::string tracking_mode;         // FD_MODE: FA / CPA / SPA / TPA
};

struct BackendInfo {
    std::string name;
    std::string config_file;
    int         phase = 0;    // BE_PHASE: 0 / +1 / -1
    int         dcc   = 0;    // BE_DCC: 0 / 1
    double      delay = 0.0;  // BE_DELAY (seconds)
};

/// Optional per-subintegration pointing & auxiliary plasma columns (SoA layout).
struct SubintPointing {
    std::vector<double> lst_sec;
    std::vector<double> ra_deg;
    std::vector<double> dec_deg;
    std::vector<double> glon_deg;
    std::vector<double> glat_deg;
    std::vector<float>  fd_ang_deg;
    std::vector<float>  pos_ang_deg;
    std::vector<float>  par_ang_deg;
    std::vector<float>  tel_az_deg;
    std::vector<float>  tel_zen_deg;
    std::vector<double> aux_dm;
    std::vector<double> aux_rm;

    void resize(std::size_t nsub) {
        lst_sec.assign(nsub, 0.0);
        ra_deg.assign(nsub, 0.0);
        dec_deg.assign(nsub, 0.0);
        glon_deg.assign(nsub, 0.0);
        glat_deg.assign(nsub, 0.0);
        fd_ang_deg.assign(nsub, 0.0f);
        pos_ang_deg.assign(nsub, 0.0f);
        par_ang_deg.assign(nsub, 0.0f);
        tel_az_deg.assign(nsub, 0.0f);
        tel_zen_deg.assign(nsub, 0.0f);
        aux_dm.assign(nsub, 0.0);
        aux_rm.assign(nsub, 0.0);
    }

    std::size_t size() const noexcept { return lst_sec.size(); }
};

struct ObsMetadata {
    std::string source_name;
    std::string telescope;
    std::string observer;
    std::string project_id;
    std::string obs_mode          = "PSR";      // PSR / CAL
    std::string epochs_convention = "STT_MJD";  // STT_MJD / MIDTIME / VALID

    MJD    start_epoch;
    double ra_rad          = 0.0;
    double dec_rad         = 0.0;
    double centre_freq_mhz = 0.0;
    double bandwidth_mhz   = 0.0;  // May be negative for descending channel frequencies

    /// Telescope geocentric position in the ITRF, kilometres, read from the
    /// PSRFITS PRIMARY keywords ANT_X/ANT_Y/ANT_Z (stored there in metres).
    /// Absent when the file carries the '*' placeholder.
    std::optional<std::array<double, 3>> antenna_xyz_km;

    std::optional<ReceiverInfo>   receiver;
    std::optional<BackendInfo>    backend;
    std::optional<SubintPointing> pointing;
    std::optional<std::string>    ephemeris_par;  // Raw PSRPARAM text
    std::optional<std::string>    predictor_raw;  // Raw POLYCO / T2PREDICT text
};

} // namespace phasar
