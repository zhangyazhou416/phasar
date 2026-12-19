// _phasar — pybind11 extension exposing the Phasar C++17 library to Python.
//
// The binding centres on the `phasar.Archive` class, whose `data()` property
// returns a NumPy array that aliases the C++ sample buffer DIRECTLY (zero
// copy): writes through NumPy mutate the archive and vice versa. Lifetime is
// managed by keeping the owning Python Archive object as the NumPy array's
// `base`, so the C++ buffer cannot be freed while a view exists.

#include <pybind11/pybind11.h>
#include <pybind11/numpy.h>
#include <pybind11/stl.h>

#include <phasar/core/error.hpp>
#include <phasar/core/log.hpp>
#include <phasar/io/codec.hpp>
#include <phasar/ops/archive_diff.hpp>
#include <phasar/ops/baseline.hpp>
#include <phasar/ops/dispersion.hpp>
#include <phasar/ops/dm_search.hpp>
#include <phasar/ops/dynamic_spectrum.hpp>
#include <phasar/ops/frequency_offset.hpp>
#include <phasar/ops/period_offset.hpp>
#include <phasar/ops/profile_stats.hpp>
#include <phasar/ops/scrunch.hpp>
#include <phasar/ops/single_pulse.hpp>
#include <phasar/ops/smooth.hpp>
#include <phasar/ops/spectral_power.hpp>
#include <phasar/pol/faraday.hpp>
#include <phasar/pol/flux_cal.hpp>
#include <phasar/pol/reception.hpp>
#include <phasar/pol/stokes.hpp>
#include <phasar/rfi/median_iqr.hpp>
#include <phasar/rfi/sum_threshold.hpp>
#include <phasar/timing/mtm.hpp>

namespace py = pybind11;

namespace {

/// Wrap an Archive's per-(subint, chan) weights or frequencies as a NumPy
/// array that aliases the std::vector inside the archive, with the Python
/// Archive object as `base` to pin the owner.
template <typename T>
py::array_t<T> vector_view(std::vector<T>& values, py::object owner,
                           std::size_t nsub, std::size_t nchan) {
    return py::array_t<T>(
        {static_cast<py::ssize_t>(nsub), static_cast<py::ssize_t>(nchan)},
        {static_cast<py::ssize_t>(nchan * sizeof(T)), static_cast<py::ssize_t>(sizeof(T))},
        values.data(), owner);
}

} // namespace

PYBIND11_MODULE(_phasar, m) {
    m.doc() = "Phasar: modern C++17 pulsar folded-archive toolkit (zero-copy NumPy)";

    // ---- logging ----------------------------------------------------------
    py::module_ log_module = m.def_submodule("log");
    py::enum_<phasar::log::Level>(log_module, "Level")
        .value("trace", phasar::log::Level::Trace)
        .value("debug", phasar::log::Level::Debug)
        .value("info",  phasar::log::Level::Info)
        .value("warn",  phasar::log::Level::Warn)
        .value("error", phasar::log::Level::Error)
        .value("off",   phasar::log::Level::Off)
        .export_values();
    log_module.def("init", [](phasar::log::Level level) {
        phasar::log::Config cfg;
        cfg.default_level = level;
        phasar::log::init(cfg);
    }, py::arg("level") = phasar::log::Level::Warn);
    log_module.def("set_level", [](phasar::log::Level level) {
        phasar::log::set_level(level);
    });

    // ---- Archive ----------------------------------------------------------
    py::class_<phasar::Archive, std::shared_ptr<phasar::Archive>>(m, "Archive")
        .def(py::init([](std::size_t nsub, std::size_t npol, std::size_t nchan,
                         std::size_t nbin) {
                 return std::make_shared<phasar::Archive>(nsub, npol, nchan, nbin);
             }),
             py::arg("nsub") = 1, py::arg("npol") = 1, py::arg("nchan") = 1,
             py::arg("nbin") = 1)
        .def_property_readonly("nsub", &phasar::Archive::nsub)
        .def_property_readonly("npol", &phasar::Archive::npol)
        .def_property_readonly("nchan", &phasar::Archive::nchan)
        .def_property_readonly("nbin", &phasar::Archive::nbin)
        .def_property_readonly("shape", [](const phasar::Archive& a) {
            return py::make_tuple(a.nsub(), a.npol(), a.nchan(), a.nbin());
        })
        // Zero-copy sample cube: [nsub, npol, nchan, nbin] float32, writable,
        // aliasing the C++ buffer; `py::cast(this)` pins the owner object.
        // Header-only archives (no sample buffer) expose an empty array.
        .def("data", [](py::object self) {
            const auto& arch = *self.cast<std::shared_ptr<phasar::Archive>>();
            if (arch.total_samples() == 0) {
                return py::array_t<float>(std::vector<py::ssize_t>{0});
            }
            return py::array_t<float>(
                {static_cast<py::ssize_t>(arch.nsub()), static_cast<py::ssize_t>(arch.npol()),
                 static_cast<py::ssize_t>(arch.nchan()), static_cast<py::ssize_t>(arch.nbin())},
                {static_cast<py::ssize_t>(arch.npol() * arch.nchan() * arch.nbin() * sizeof(float)),
                 static_cast<py::ssize_t>(arch.nchan() * arch.nbin() * sizeof(float)),
                 static_cast<py::ssize_t>(arch.nbin() * sizeof(float)),
                 static_cast<py::ssize_t>(sizeof(float))},
                arch.raw_data(), self);
        })
        .def_property("weights",
                      [](py::object self) -> py::array_t<float> {
                          auto& arch = *self.cast<std::shared_ptr<phasar::Archive>>();
                          return vector_view(arch.weights, self, arch.nsub(), arch.nchan());
                      },
                      [](phasar::Archive& a, py::array_t<float> w) {
                          auto buf = w.request();
                          if (static_cast<std::size_t>(buf.size) != a.nsub() * a.nchan()) {
                              throw phasar::Error(phasar::ErrorCode::InvalidArgument,
                                                  "weights array shape mismatch");
                          }
                          std::copy_n(static_cast<const float*>(buf.ptr),
                                      a.nsub() * a.nchan(), a.weights.begin());
                      })
        .def_property("frequencies",
                      [](py::object self) -> py::array_t<double> {
                          auto& arch = *self.cast<std::shared_ptr<phasar::Archive>>();
                          return vector_view(arch.freqs_mhz, self, arch.nsub(), arch.nchan());
                      },
                      [](phasar::Archive& a, py::array_t<double> f) {
                          auto buf = f.request();
                          if (static_cast<std::size_t>(buf.size) != a.nsub() * a.nchan()) {
                              throw phasar::Error(phasar::ErrorCode::InvalidArgument,
                                                  "frequencies array shape mismatch");
                          }
                          std::copy_n(static_cast<const double*>(buf.ptr),
                                      a.nsub() * a.nchan(), a.freqs_mhz.begin());
                      })
        .def_property_readonly("total_duration_sec", &phasar::Archive::total_duration_sec)
        .def_property_readonly("weighted_centre_freq_mhz", &phasar::Archive::weighted_centre_freq_mhz)
        // ---- metadata -----------------------------------------------------
        .def_property("name",
                      [](const phasar::Archive& a) { return a.meta.source_name; },
                      [](phasar::Archive& a, const std::string& v) { a.meta.source_name = v; })
        .def_property("telescope",
                      [](const phasar::Archive& a) { return a.meta.telescope; },
                      [](phasar::Archive& a, const std::string& v) { a.meta.telescope = v; })
        .def_property("dm",
                      [](const phasar::Archive& a) { return a.state.dm; },
                      [](phasar::Archive& a, double v) { a.state.dm = v; })
        .def_property("rm",
                      [](const phasar::Archive& a) { return a.state.rm; },
                      [](phasar::Archive& a, double v) { a.state.rm = v; })
        .def_property_readonly("dedispersed",
                               [](const phasar::Archive& a) { return a.state.dedispersed; })
        .def_property_readonly("pol_state",
                               [](const phasar::Archive& a) {
                                   return std::string(phasar::to_string(a.state.pol_state));
                               })
        .def("validate", [](phasar::Archive& a) { a.validate(); })
        .def("__repr__", [](const phasar::Archive& a) {
            return "<phasar.Archive '" + a.meta.source_name + "' shape=(" +
                   std::to_string(a.nsub()) + "," + std::to_string(a.npol()) + "," +
                   std::to_string(a.nchan()) + "," + std::to_string(a.nbin()) + ")>";
        });

    // ---- I/O --------------------------------------------------------------
    m.def("load",
          [](const std::string& path, bool load_data) {
              phasar::io::ReadOptions opt;
              opt.load_data = load_data;
              return std::make_shared<phasar::Archive>(
                  phasar::io::load_archive(path, opt));
          },
          py::arg("path"), py::arg("load_data") = true,
          "Load an archive (PSRFITS); load_data=False reads metadata only.");
    m.def("save",
          [](std::shared_ptr<phasar::Archive> arch, const std::string& path,
             const std::string& storage, bool overwrite) {
              phasar::io::WriteOptions opt;
              opt.overwrite = overwrite;
              opt.storage = (storage == "float32")
                                ? phasar::io::WriteOptions::StorageType::Float32
                                : phasar::io::WriteOptions::StorageType::Int16Scaled;
              phasar::io::save_archive(*arch, path, opt);
          },
          py::arg("archive"), py::arg("path"), py::arg("storage") = "int16",
          py::arg("overwrite") = false);

    // ---- signal operators -------------------------------------------------
    m.def("dedisperse",
          [](std::shared_ptr<phasar::Archive> arch, py::object dm, py::object ref_freq) {
              phasar::ops::DedisperseOptions opt;
              if (!dm.is_none())          opt.dm = py::cast<double>(dm);
              if (!ref_freq.is_none())    opt.ref_freq_mhz = py::cast<double>(ref_freq);
              phasar::ops::dedisperse(*arch, opt);
          },
          py::arg("archive"), py::arg("dm") = py::none(), py::arg("ref_freq") = py::none());
    m.def("fscrunch",
          [](std::shared_ptr<phasar::Archive> arch, std::size_t factor) {
              phasar::ops::fscrunch(*arch, factor);
          },
          py::arg("archive"), py::arg("factor") = 0);
    m.def("tscrunch",
          [](std::shared_ptr<phasar::Archive> arch, std::size_t factor) {
              phasar::ops::tscrunch(*arch, factor);
          },
          py::arg("archive"), py::arg("factor") = 0);
    m.def("pscrunch", [](std::shared_ptr<phasar::Archive> arch) {
        phasar::ops::pscrunch(*arch);
    });
    m.def("bscrunch", [](std::shared_ptr<phasar::Archive> arch, std::size_t factor) {
        phasar::ops::bscrunch(*arch, factor);
    });
    m.def("remove_baseline", [](std::shared_ptr<phasar::Archive> arch,
                                double duty_cycle) {
        phasar::ops::BaselineOptions opt;
        opt.duty_cycle = duty_cycle;
        phasar::ops::remove_baseline(*arch, opt);
    }, py::arg("archive"), py::arg("duty_cycle") = 0.15);

    // ---- polarization -----------------------------------------------------
    m.def("convert_state", [](std::shared_ptr<phasar::Archive> arch,
                              const std::string& target) {
        phasar::PolState state = phasar::PolState::Stokes;
        if (target == "Coherence")    state = phasar::PolState::Coherence;
        else if (target == "PPQQ")    state = phasar::PolState::PPQQ;
        else if (target == "Intensity") state = phasar::PolState::Intensity;
        else if (target != "Stokes") {
            throw phasar::Error(phasar::ErrorCode::InvalidArgument,
                                "Unknown pol state '" + target + "'");
        }
        phasar::pol::convert_state(*arch, state);
    }, py::arg("archive"), py::arg("target") = "Stokes");
    m.def("defaraday",
          [](std::shared_ptr<phasar::Archive> arch, py::object rm, py::object ref_freq) {
              phasar::pol::DefaradayOptions opt;
              if (!rm.is_none())       opt.rm = py::cast<double>(rm);
              if (!ref_freq.is_none()) opt.ref_freq_mhz = py::cast<double>(ref_freq);
              phasar::pol::defaraday(*arch, opt);
          },
          py::arg("archive"), py::arg("rm") = py::none(), py::arg("ref_freq") = py::none());
    m.def("rm_synthesis",
          [](std::shared_ptr<phasar::Archive> arch, double rm_min, double rm_max,
             double rm_step) {
              phasar::pol::RmSynthesisOptions opt;
              opt.rm_min = rm_min;
              opt.rm_max = rm_max;
              opt.rm_step = rm_step;
              return phasar::pol::rm_synthesis(*arch, opt);
          },
          py::arg("archive"), py::arg("rm_min") = -2000.0, py::arg("rm_max") = 2000.0,
          py::arg("rm_step") = 1.0);

    // ---- RFI excision -----------------------------------------------------
    m.def("zap_iqr", [](std::shared_ptr<phasar::Archive> arch, double threshold) {
        phasar::rfi::IqrZapOptions opt;
        opt.threshold = threshold;
        return phasar::rfi::zap_iqr(*arch, opt);
    }, py::arg("archive"), py::arg("threshold") = 3.0);
    m.def("zap_median", [](std::shared_ptr<phasar::Archive> arch, std::size_t window,
                           double threshold) {
        phasar::rfi::MedianZapOptions opt;
        opt.window = window;
        opt.threshold = threshold;
        return phasar::rfi::zap_median(*arch, opt);
    }, py::arg("archive"), py::arg("window") = 11, py::arg("threshold") = 4.0);
    m.def("zap_sum_threshold", [](std::shared_ptr<phasar::Archive> arch,
                                  double first_threshold) {
        phasar::rfi::SumThresholdOptions opt;
        opt.first_threshold = first_threshold;
        return phasar::rfi::zap_sum_threshold(*arch, opt);
    }, py::arg("archive"), py::arg("first_threshold") = 6.0);

    // ---- Profile statistics & widths ----------------------------------
    m.def("profile_stats", [](std::shared_ptr<phasar::Archive> arch, double duty) {
        return phasar::ops::summarize_archive(*arch, duty);
    }, py::arg("archive"), py::arg("duty_cycle") = 0.15,
       "Integrated profile statistics (S/N, peak, widths W10/W50/Weq)");

    // ---- DM search -----------------------------------------------------
    m.def("dm_search", [](std::shared_ptr<phasar::Archive> arch,
                          double dm_min, double dm_max, double dm_step) {
        phasar::ops::DmSearchOptions opt;
        opt.dm_min = dm_min; opt.dm_max = dm_max; opt.dm_step = dm_step;
        return phasar::ops::dm_search(*arch, opt);
    }, py::arg("archive"), py::arg("dm_min") = 0.0, py::arg("dm_max") = 500.0,
       py::arg("dm_step") = 1.0, "Grid-search for optimal DM");

    // ---- Period offset search ------------------------------------------
    m.def("period_offset_search", [](std::shared_ptr<phasar::Archive> arch,
                                     double range_us, double step_us) {
        phasar::ops::PeriodOffsetOptions opt;
        opt.range_us = range_us; opt.step_us = step_us;
        return phasar::ops::search_period_offset(*arch, opt);
    }, py::arg("archive"), py::arg("range_us") = 10.0, py::arg("step_us") = 0.5,
       "Sweep folding-period offset for best S/N");

    // ---- Frequency offset search ---------------------------------------
    m.def("frequency_offset_search", [](std::shared_ptr<phasar::Archive> arch,
                                        int ntrial) {
        phasar::ops::FrequencyOffsetOptions opt;
        opt.ntrial = ntrial;
        return phasar::ops::search_frequency_offset(*arch, opt);
    }, py::arg("archive"), py::arg("ntrials") = 100,
       "Sweep channel-frequency offset for best dedispersed S/N");

    // ---- Dynamic spectrum ----------------------------------------------
    m.def("dynamic_spectrum", [](std::shared_ptr<phasar::Archive> arch,
                                 const py::array_t<float>& template_profile,
                                 bool fit_shift) {
        std::vector<float> tmpl(template_profile.data(),
                                template_profile.data() + template_profile.size());
        phasar::ops::DynamicSpectrumOptions opt;
        opt.fit_shift = fit_shift;
        return phasar::ops::dynamic_spectrum(*arch, tmpl, opt);
    }, py::arg("archive"), py::arg("template"), py::arg("fit_shift") = true,
       "Flux(t, f) by fitting each profile against a standard");

    // ---- Spectral power --------------------------------------------------
    m.def("total_flux_spectrum", [](std::shared_ptr<phasar::Archive> arch,
                                    double duty) {
        return phasar::ops::total_flux_spectrum(*arch, duty);
    }, py::arg("archive"), py::arg("duty_cycle") = 0.15,
       "Per-channel total flux above baseline");

    // ---- PCA (eigenprofiles) -------------------------------------------
    m.def("profile_pca", [](std::shared_ptr<phasar::Archive> arch,
                            std::size_t components) {
        phasar::ops::PcaOptions opt;
        opt.components = components;
        return phasar::ops::profile_pca(*arch, opt);
    }, py::arg("archive"), py::arg("components") = 5,
       "Principal component analysis of the pulse stack");

    // ---- Profile smoothing -----------------------------------------------
    m.def("smooth", [](std::shared_ptr<phasar::Archive> arch,
                       const std::string& method, bool normalize) {
        phasar::ops::SmoothOptions opt;
        if (method == "gaussian") opt.method = phasar::ops::SmoothMethod::Gaussian;
        else if (method == "boxcar") opt.method = phasar::ops::SmoothMethod::Boxcar;
        else opt.method = phasar::ops::SmoothMethod::Sinc;
        opt.normalize = normalize;
        phasar::ops::smooth_archive(*arch, opt);
    }, py::arg("archive"), py::arg("method") = "sinc",
       py::arg("normalize") = false, "Adaptive profile denoising");

    // ---- Single-pulse analysis ------------------------------------------
    m.def("single_pulses", [](std::shared_ptr<phasar::Archive> arch,
                              const std::string& method, double phase,
                              double width) {
        phasar::ops::SinglePulseOptions opt;
        if (method == "peak") opt.method = phasar::ops::PulseFluxMethod::Peak;
        else if (method == "phase") opt.method = phasar::ops::PulseFluxMethod::FixedPhase;
        else opt.method = phasar::ops::PulseFluxMethod::Total;
        opt.phase_centre = phase; opt.window_turns = width;
        return phasar::ops::measure_single_pulses(*arch, opt);
    }, py::arg("archive"), py::arg("method") = "total",
       py::arg("phase") = 0.0, py::arg("width") = 0.0,
       "Per-sub-integration pulse flux measurements");

    // ---- MTM (Matrix Template Matching) ---------------------------------
    m.def("mtm_fit", [](const py::array_t<float>& obs_I,
                        const py::array_t<float>& obs_Q,
                        const py::array_t<float>& obs_U,
                        const py::array_t<float>& obs_V,
                        const py::array_t<float>& tmpl_I,
                        const py::array_t<float>& tmpl_Q,
                        const py::array_t<float>& tmpl_U,
                        const py::array_t<float>& tmpl_V,
                        std::size_t max_harmonic) {
        phasar::timing::MtmOptions opt;
        opt.max_harmonic = max_harmonic;
        return phasar::timing::mtm_fit(
            obs_I.data(), obs_Q.data(), obs_U.data(), obs_V.data(),
            tmpl_I.data(), tmpl_Q.data(), tmpl_U.data(), tmpl_V.data(),
            obs_I.size(), opt);
    }, py::arg("obs_I"), py::arg("obs_Q"), py::arg("obs_U"), py::arg("obs_V"),
       py::arg("tmpl_I"), py::arg("tmpl_Q"), py::arg("tmpl_U"), py::arg("tmpl_V"),
       py::arg("max_harmonic") = 0,
       "Full-Stokes Matrix Template Matching shift measurement");

    // ---- Polarisation calibration ----------------------------------------
    m.def("estimate_reception", [](std::shared_ptr<phasar::Archive> cal_on,
                                   std::shared_ptr<phasar::Archive> cal_off) {
        return phasar::pol::estimate_reception(*cal_on, *cal_off);
    }, py::arg("cal_on"), py::arg("cal_off"),
       "Estimate instrumental polarisation parameters from CAL data");

    m.def("correct_reception", [](std::shared_ptr<phasar::Archive> arch,
                                  const std::vector<phasar::pol::ReceptionParameters>& params) {
        phasar::pol::correct_reception(*arch, params);
    }, py::arg("archive"), py::arg("params"),
       "Apply inverse Mueller matrix polarisation correction");

    // ---- Flux calibration -------------------------------------------------
    m.def("calibrate_flux", [](std::shared_ptr<phasar::Archive> standard,
                               double ref_flux_jy, double ref_freq_mhz,
                               double spectral_index) {
        phasar::pol::FluxCalibrationOptions opt;
        opt.reference_flux_jy = ref_flux_jy;
        opt.reference_freq_mhz = ref_freq_mhz;
        opt.spectral_index = spectral_index;
        return phasar::pol::calibrate_flux(*standard, opt);
    }, py::arg("standard"), py::arg("ref_flux_jy"), py::arg("ref_freq_mhz") = 1400.0,
       py::arg("spectral_index") = 0.0,
       "Measure per-channel Jy scale factors from a standard source");

    m.def("apply_flux_scale", [](std::shared_ptr<phasar::Archive> arch,
                                 const std::vector<double>& scale_jy) {
        phasar::pol::apply_flux_scale(*arch, scale_jy);
    }, py::arg("archive"), py::arg("scale_factors_jy"),
       "Apply flux scale factors (convert to Jansky)");
}
