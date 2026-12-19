// psrpac — polarisation calibration: estimate instrumental reception
// parameters from noise-diode observations and/or correct pulsar archives
// with a pre-computed calibration model (replaces PSRCHIVE pac).

#include "common.hpp"

#include <fstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/scrunch.hpp"
#include "phasar/pol/flux_cal.hpp"
#include "phasar/pol/reception.hpp"
#include "phasar/pol/stokes.hpp"

namespace {

using namespace phasar;

/// Serialise / deserialise a vector of ReceptionParameters to/from JSON.
nlohmann::json params_to_json(const std::vector<pol::ReceptionParameters>& params) {
    nlohmann::json array = nlohmann::json::array();
    for (const auto& p : params) {
        nlohmann::json entry;
        entry["gain_a"]             = p.gain_a;
        entry["gain_b"]             = p.gain_b;
        entry["differential_phase"] = p.differential_phase;
        entry["leakage_ab"]         = p.leakage_ab;
        entry["leakage_ba"]         = p.leakage_ba;
        entry["absolute_angle"]     = p.absolute_angle;
        array.push_back(entry);
    }
    return array;
}

std::vector<pol::ReceptionParameters> json_to_params(const nlohmann::json& json) {
    std::vector<pol::ReceptionParameters> params;
    for (const auto& entry : json) {
        pol::ReceptionParameters p;
        if (entry.contains("gain_a"))             p.gain_a = entry["gain_a"];
        if (entry.contains("gain_b"))             p.gain_b = entry["gain_b"];
        if (entry.contains("differential_phase")) p.differential_phase = entry["differential_phase"];
        if (entry.contains("leakage_ab"))         p.leakage_ab = entry["leakage_ab"];
        if (entry.contains("leakage_ba"))         p.leakage_ba = entry["leakage_ba"];
        if (entry.contains("absolute_angle"))     p.absolute_angle = entry["absolute_angle"];
        params.push_back(p);
    }
    return params;
}

} // namespace

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------

int main(int argc, char** argv) {
    CLI::App app{"Polarisation calibration: estimate instrumental reception "
                 "parameters from noise-diode observations and correct "
                 "pulsar archives (replaces pac)",
                 "psrpac"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrpac");

    std::string pulsar_file;
    std::string cal_on_file;
    std::string cal_off_file;
    std::string model_file;
    std::string save_model_file;
    std::string flux_standard_file;
    double      flux_jy        = 0.0;
    double      flux_ref_freq  = 1400.0;
    double      flux_alpha     = 0.0;
    std::string output;
    bool        in_place       = false;
    bool        overwrite      = false;
    bool        estimate_only  = false;
    double      duty_cycle     = 0.15;
    double      cal_stokes_q   = 1.0;

    app.add_option("file", pulsar_file,
                   "Pulsar archive to calibrate")->required();
    app.add_option("--cal", cal_on_file,
                   "Noise-diode CAL-ON observation archive");
    app.add_option("--cal-off", cal_off_file,
                   "Noise-diode CAL-OFF observation archive (omit if --cal "
                   "is already diode-differenced)");
    app.add_option("--model", model_file,
                   "Read a pre-computed reception model from this JSON file "
                   "instead of estimating from CAL data");
    app.add_option("--save-model", save_model_file,
                   "Write the estimated reception parameters to this JSON file");
    app.add_option("--flux-cal", flux_standard_file,
                   "Flux-calibrate with this standard-source observation");
    app.add_option("--flux-jy", flux_jy,
                   "Known flux density of the standard source at the "
                   "reference frequency [Jy]");
    app.add_option("--flux-ref-freq", flux_ref_freq,
                   "Reference frequency of the flux density [MHz]");
    app.add_option("--flux-alpha", flux_alpha,
                   "Spectral index of the standard source (S ∝ ν^α)");
    app.add_option("-o,--output", output, "Calibrated archive path");
    app.add_flag("-m,--in-place", in_place, "Modify the input archive in place");
    app.add_flag("-f,--force", overwrite, "Overwrite output file if it exists");
    app.add_flag("--estimate-only", estimate_only,
                 "Only estimate and print the per-channel reception "
                 "parameters (JSON), without applying them");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction (default 0.15)");
    app.add_option("--cal-stokes-q", cal_stokes_q,
                   "Q / I ratio of the calibration signal (default 1.0 for a "
                   "pure noise diode in receptor A)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();

        // ---- 1. Reception parameters ------------------------------------
        std::vector<pol::ReceptionParameters> reception;
        if (!model_file.empty()) {
            std::ifstream model_in(model_file);
            if (!model_in.is_open()) {
                PHASAR_THROW(IoError, "Cannot open model file '{}'",
                             model_file);
            }
            const nlohmann::json model_json = nlohmann::json::parse(model_in);
            reception = json_to_params(model_json);
            PHASAR_LOG_INFO("cli",
                            "psrpac: loaded {} reception parameters from '{}'",
                            reception.size(), model_file);
        } else if (!cal_on_file.empty()) {
            const Archive cal_on = registry.load(cal_on_file);
            Archive cal_off = cal_on;
            if (!cal_off_file.empty()) {
                cal_off = registry.load(cal_off_file);
            }
            pol::ReceptionEstimateOptions est_opt;
            est_opt.baseline_duty_cycle = duty_cycle;
            est_opt.cal_stokes_q = cal_stokes_q;
            // Set I_c = Q_c (diode in A only; pure linear polarisation).
            est_opt.cal_stokes_i = cal_stokes_q;
            est_opt.cal_stokes_u = 0.0;
            est_opt.cal_stokes_v = 0.0;
            reception = pol::estimate_reception(cal_on, cal_off, est_opt);
            PHASAR_LOG_INFO("cli",
                            "psrpac: estimated {} reception parameters from "
                            "CAL data",
                            reception.size());
        } else {
            PHASAR_LOG_WARN("cli",
                            "psrpac: no calibration source (--cal or --model) "
                            "— no polarisation correction will be applied");
        }

        if (!save_model_file.empty() && !reception.empty()) {
            std::ofstream out(save_model_file);
            if (!out.is_open()) {
                PHASAR_THROW(IoError, "Cannot open '{}' for writing",
                             save_model_file);
            }
            out << params_to_json(reception).dump(2) << "\n";
            PHASAR_LOG_INFO("cli",
                            "psrpac: wrote {} reception parameters to '{}'",
                            reception.size(), save_model_file);
        }

        if (estimate_only) {
            std::cout << params_to_json(reception).dump(2) << "\n";
            return;
        }

        // ---- 2. Load and correct the pulsar archive --------------------
        Archive pulsar = registry.load(pulsar_file);

        // Convert to Stokes for the correction (correct_reception
        // converts automatically if needed).
        if (!reception.empty()) {
            PHASAR_LOG_INFO("cli",
                            "psrpac: applying polarisation correction …");
            pol::correct_reception(pulsar, reception);
        }

        // ---- 3. Flux calibration (optional) ----------------------------
        if (!flux_standard_file.empty() && flux_jy > 0.0) {
            PHASAR_LOG_INFO("cli",
                            "psrpac: measuring flux scale from '{}' …",
                            flux_standard_file);
            Archive flux_standard = registry.load(flux_standard_file);
            pol::convert_state(flux_standard, PolState::Intensity);
            ops::tscrunch(flux_standard);
            ops::pscrunch(flux_standard);

            pol::FluxCalibrationOptions flux_opt;
            flux_opt.reference_flux_jy   = flux_jy;
            flux_opt.reference_freq_mhz  = flux_ref_freq;
            flux_opt.spectral_index      = flux_alpha;
            flux_opt.baseline_duty_cycle = duty_cycle;
            const pol::FluxCalibrationResult flux_result =
                pol::calibrate_flux(flux_standard, flux_opt);

            PHASAR_LOG_INFO("cli",
                            "psrpac: applying flux calibration ({} channels) …",
                            flux_result.scale_factors_jy.size());
            pol::apply_flux_scale(pulsar, flux_result.scale_factors_jy);
        }

        // ---- 4. Write the calibrated archive ---------------------------
        if (output.empty() && !in_place) {
            PHASAR_THROW(InvalidArgument,
                         "Specify -o/--output or -m/--in-place (or "
                         "--estimate-only to print the model)");
        }
        io::WriteOptions write_opts;
        write_opts.overwrite = overwrite || in_place;
        if (in_place) {
            registry.save(pulsar, pulsar_file, "psrfits", write_opts);
            PHASAR_LOG_INFO("cli", "psrpac: updated {} in place", pulsar_file);
        } else {
            registry.save(pulsar, output, "psrfits", write_opts);
            PHASAR_LOG_INFO("cli", "psrpac: wrote calibrated archive to {}",
                            output);
        }
    });
}