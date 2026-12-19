// psrstat — print profile statistics of pulsar archives: integrated S/N,
// peak, mean/RMS, off-pulse baseline, flux and pulse widths (replaces the
// profile-statistics attributes of PSRCHIVE psrstat).

#include "common.hpp"

#include <algorithm>
#include <cctype>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/profile_stats.hpp"

namespace {

using namespace phasar;

std::vector<std::string> split_csv(const std::string& text) {
    std::vector<std::string> out;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ',')) {
        std::size_t start = 0;
        while (start < item.size() &&
               std::isspace(static_cast<unsigned char>(item[start])) != 0) {
            ++start;
        }
        std::size_t end = item.size();
        while (end > start &&
               std::isspace(static_cast<unsigned char>(item[end - 1])) != 0) {
            --end;
        }
        if (end > start) {
            out.push_back(item.substr(start, end - start));
        }
    }
    return out;
}

std::string format_number(double value, int precision = 6) {
    std::ostringstream oss;
    oss << std::setprecision(precision) << value;
    return oss.str();
}

std::string query_stat(const Archive& arch, const ops::ArchiveSummary& summary,
                       const std::string& filename, const std::string& field) {
    if (field == "file") return filename;
    if (field == "name") return arch.meta.source_name;
    if (field == "nsub") return std::to_string(summary.nsub);
    if (field == "npol") return std::to_string(summary.npol);
    if (field == "nchan") return std::to_string(summary.nchan);
    if (field == "nbin") return std::to_string(summary.nbin);
    if (field == "profiles") return std::to_string(summary.profiles_used);
    const ops::ProfileSummary& p = summary.integrated;
    if (field == "snr") return format_number(p.snr);
    if (field == "peak") return format_number(p.peak);
    if (field == "peak_phase") return format_number(p.peak_phase, 5);
    if (field == "mean") return format_number(p.mean);
    if (field == "rms") return format_number(p.rms);
    if (field == "baseline") return format_number(p.offpulse_mean);
    if (field == "offpulse_rms") return format_number(p.offpulse_rms);
    if (field == "flux") return format_number(p.excess_integral);
    if (field == "weq") return format_number(p.widths.equivalent_width_phase, 5);
    if (field == "w50") return format_number(p.widths.w50_phase, 5);
    if (field == "w10") return format_number(p.widths.w10_phase, 5);
    throw Error(ErrorCode::InvalidArgument, "Unknown psrstat field: '" + field + "'");
}

} // namespace

int main(int argc, char** argv) {
    CLI::App app{"Print pulsar profile statistics: S/N, peak, mean/RMS, off-pulse "
                 "baseline, flux and widths W10/W50/equivalent width "
                 "(replaces psrstat profile attributes)",
                 "psrstat"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrstat");

    std::vector<std::string> files;
    std::string columns =
        "file,name,nsub,nbin,snr,peak,peak_phase,mean,rms,flux,w50,w10";
    bool no_header = false;
    double duty_cycle = 0.15;

    app.add_option("files", files, "Input archive file(s)")->required();
    app.add_option("-c,--columns", columns,
                   "Comma-separated fields: file,name,nsub,npol,nchan,nbin,profiles,"
                   "snr,peak,peak_phase,mean,rms,baseline,offpulse_rms,flux,weq,w50,w10");
    app.add_flag("--no-header", no_header, "Omit the table header row");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of phase (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        const std::vector<std::string> fields = split_csv(columns);
        if (fields.empty()) {
            PHASAR_THROW(InvalidArgument, "psrstat: empty column list");
        }

        std::vector<std::vector<std::string>> table;
        if (!no_header) {
            table.push_back(fields);
        }
        for (const std::string& file : files) {
            const Archive arch = registry.load(file);
            const ops::ArchiveSummary summary =
                ops::summarize_archive(arch, duty_cycle);
            std::vector<std::string> row;
            row.reserve(fields.size());
            for (const std::string& field : fields) {
                row.push_back(query_stat(arch, summary, file, field));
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
                std::cout << std::left << std::setw(static_cast<int>(widths[i]))
                          << row[i];
            }
            std::cout << '\n';
        }
    });
}