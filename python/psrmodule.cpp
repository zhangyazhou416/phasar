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
#include <phasar/ops/dispersion.hpp>
#include <phasar/ops/scrunch.hpp>
#include <phasar/ops/baseline.hpp>
#include <phasar/pol/faraday.hpp>
#include <phasar/pol/stokes.hpp>
#include <phasar/rfi/median_iqr.hpp>
#include <phasar/rfi/sum_threshold.hpp>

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
}
