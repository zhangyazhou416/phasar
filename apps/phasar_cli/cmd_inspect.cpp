#include "commands.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/io/fits_hdu_handler.hpp"

namespace phasar::cli {

namespace {

std::vector<std::string> split_csv(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream        ss(text);
    std::string              item;
    while (std::getline(ss, item, ',')) {
        std::size_t start = 0;
        while (start < item.size() && std::isspace(static_cast<unsigned char>(item[start])) != 0) {
            ++start;
        }
        std::size_t end = item.size();
        while (end > start && std::isspace(static_cast<unsigned char>(item[end - 1])) != 0) {
            --end;
        }
        if (end > start) {
            out.push_back(item.substr(start, end - start));
        }
    }
    return out;
}

std::string format_double(double v, int prec = 4) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(prec) << v;
    return oss.str();
}

std::string query_field(const Archive& arch, const std::string& filename, const std::string& key) {
    if (key == "file")      return filename;
    if (key == "name")      return arch.meta.source_name;
    if (key == "nbin")      return std::to_string(arch.nbin());
    if (key == "nchan")     return std::to_string(arch.nchan());
    if (key == "npol")      return std::to_string(arch.npol());
    if (key == "nsub")      return std::to_string(arch.nsub());
    if (key == "dm")        return format_double(arch.state.dm, 6);
    if (key == "rm")        return format_double(arch.state.rm, 4);
    if (key == "freq")      return format_double(arch.meta.centre_freq_mhz, 3);
    if (key == "bw")        return format_double(arch.meta.bandwidth_mhz, 3);
    if (key == "length")    return format_double(arch.total_duration_sec(), 3);
    if (key == "mjd")       return arch.meta.start_epoch.to_string(6);
    if (key == "state")     return std::string(to_string(arch.state.pol_state));
    if (key == "scale")     return std::string(to_string(arch.state.flux_scale));
    if (key == "site" || key == "telescope") return arch.meta.telescope;
    if (key == "observer")  return arch.meta.observer;
    if (key == "projid")    return arch.meta.project_id;
    if (key == "mode")      return arch.meta.obs_mode;
    if (key == "rcvr")      return arch.meta.receiver ? arch.meta.receiver->name : "-";
    if (key == "be")        return arch.meta.backend ? arch.meta.backend->name : "-";
    if (key == "dedisp")    return arch.state.dedispersed ? "1" : "0";
    if (key == "rmcorr")    return arch.state.faraday_corrected ? "1" : "0";
    if (key == "cal")       return arch.state.poln_calibrated ? "1" : "0";
    if (key == "history")   return std::to_string(arch.history.size());
    if (key == "hdus") {
        const auto* raw = arch.extensions.get<io::RawFitsHduExtension>();
        return raw ? std::to_string(raw->hdus.size()) : "0";
    }
    throw Error(ErrorCode::InvalidArgument, "Unknown inspect field: '" + key + "'");
}

nlohmann::json archive_to_json(const Archive& arch, const std::string& filename) {
    nlohmann::json j;
    j["file"]       = filename;
    j["name"]       = arch.meta.source_name;
    j["telescope"]  = arch.meta.telescope;
    j["observer"]   = arch.meta.observer;
    j["project_id"] = arch.meta.project_id;
    j["obs_mode"]   = arch.meta.obs_mode;
    j["shape"]      = {
        {"nsub", arch.nsub()},
        {"npol", arch.npol()},
        {"nchan", arch.nchan()},
        {"nbin", arch.nbin()},
    };
    j["freq_mhz"]     = arch.meta.centre_freq_mhz;
    j["bw_mhz"]       = arch.meta.bandwidth_mhz;
    j["length_sec"]   = arch.total_duration_sec();
    j["start_mjd"]    = arch.meta.start_epoch.to_string(12);
    j["state"]        = {
        {"pol_state", std::string(to_string(arch.state.pol_state))},
        {"flux_scale", std::string(to_string(arch.state.flux_scale))},
        {"dm", arch.state.dm},
        {"rm", arch.state.rm},
        {"dedispersed", arch.state.dedispersed},
        {"faraday_corrected", arch.state.faraday_corrected},
        {"poln_calibrated", arch.state.poln_calibrated},
    };
    if (arch.meta.receiver) {
        j["receiver"] = {
            {"name", arch.meta.receiver->name},
            {"basis", arch.meta.receiver->basis == ReceiverInfo::Basis::Circular ? "CIRC" : "LIN"},
            {"hand", arch.meta.receiver->hand},
        };
    }
    if (arch.meta.backend) {
        j["backend"] = arch.meta.backend->name;
    }
    j["history_count"] = arch.history.size();
    return j;
}

} // namespace

void register_inspect_command(CLI::App& app, const GlobalOptions& global) {
    auto* sub = app.add_subcommand(
        "inspect", "Inspect archive metadata and physical state (replaces vap/psrstat)");

    auto files     = std::make_shared<std::vector<std::string>>();
    auto cols_spec = std::make_shared<std::string>(
        "file,name,nsub,npol,nchan,nbin,freq,bw,dm,length,state,dedisp");
    auto as_json   = std::make_shared<bool>(false);
    auto no_header = std::make_shared<bool>(false);

    sub->add_option("files", *files, "Input archive file(s)")->required();
    sub->add_option("-c,--columns", *cols_spec,
                    "Comma-separated fields (file,name,nsub,npol,nchan,nbin,freq,bw,dm,rm,"
                    "length,mjd,state,scale,site,rcvr,be,dedisp,rmcorr,cal)");
    sub->add_flag("--json", *as_json, "Emit structured JSON to stdout");
    sub->add_flag("--no-header", *no_header, "Omit table header row");

    sub->callback([&global, files, cols_spec, as_json, no_header]() {
        apply_logging(global);
        const auto registry = io::CodecRegistry::create_default();

        io::ReadOptions ropt;
        ropt.load_data = false; // Fast metadata-only read

        if (*as_json) {
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& f : *files) {
                Archive arch = registry.load(f, ropt);
                arr.push_back(archive_to_json(arch, f));
            }
            std::cout << (arr.size() == 1 ? arr[0].dump(2) : arr.dump(2)) << '\n';
            return;
        }

        const auto fields = split_csv(*cols_spec);
        std::vector<std::vector<std::string>> table;
        if (!*no_header) {
            table.push_back(fields);
        }

        for (const auto& f : *files) {
            Archive                  arch = registry.load(f, ropt);
            std::vector<std::string> row;
            row.reserve(fields.size());
            for (const auto& col : fields) {
                row.push_back(query_field(arch, f, col));
            }
            table.push_back(std::move(row));
        }

        std::vector<std::size_t> widths(fields.size(), 0);
        for (const auto& row : table) {
            for (std::size_t i = 0; i < row.size(); ++i) {
                widths[i] = std::max(widths[i], row[i].size());
            }
        }

        for (const auto& row : table) {
            for (std::size_t i = 0; i < row.size(); ++i) {
                if (i > 0) {
                    std::cout << "  ";
                }
                std::cout << std::left << std::setw(static_cast<int>(widths[i])) << row[i];
            }
            std::cout << '\n';
        }
    });
}

} // namespace phasar::cli
