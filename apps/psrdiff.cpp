// psrdiff — compare two archives profile by profile: reduced chi-square,
// RMS and maximum difference (replaces PSRCHIVE psrdiff).

#include "common.hpp"

#include <cstdio>
#include <string>
#include <vector>

#include "phasar/core/error.hpp"
#include "phasar/io/codec.hpp"
#include "phasar/ops/archive_diff.hpp"

int main(int argc, char** argv) {
    using namespace phasar;

    CLI::App app{"Measure the difference between two pulse profiles: reduced "
                 "chi-square, RMS and maximum bin difference (replaces psrdiff)",
                 "psrdiff"};
    cli::GlobalOptions global;
    cli::add_global_options(app, global, "psrdiff");

    std::vector<std::string> files;
    std::string standard;
    bool weighted = false;
    bool per_pol = false;
    bool per_chan = false;
    double duty_cycle = 0.15;

    app.add_option("files", files,
                   "With --standard: data archives; without: reference_archive "
                   "data_archive")
        ->required();
    app.add_option("-s,--standard", standard,
                   "Reference archive compared against every positional data archive");
    app.add_flag("-W,--weighted", weighted,
                 "Weight each profile pair by the off-pulse baseline variances "
                 "(PSRCHIVE psrdiff -W)");
    app.add_flag("--per-pol", per_pol, "Print the breakdown by polarization");
    app.add_flag("--per-chan", per_chan, "Print the breakdown by frequency channel");
    app.add_option("--duty-cycle", duty_cycle,
                   "Off-pulse baseline fraction of phase (default 0.15)");

    return cli::run_app(app, global, argc, argv, [&]() {
        const auto registry = io::CodecRegistry::create_default();
        ops::DifferenceOptions options;
        options.weight_by_noise = weighted;
        options.baseline_duty_cycle = duty_cycle;

        std::vector<std::string> data_files;
        std::string reference_file;
        if (!standard.empty()) {
            reference_file = standard;
            data_files = files;
        } else {
            if (files.size() != 2) {
                PHASAR_THROW(InvalidArgument,
                             "psrdiff needs two archives (reference data) or -s "
                             "<standard> with data archives");
            }
            reference_file = files[0];
            data_files.push_back(files[1]);
        }
        const Archive reference = registry.load(reference_file);

        auto print_stats = [](const char* prefix, const ops::DifferenceStatistics& s) {
            std::printf("%sreduced_chisq = %.6g\n", prefix, s.reduced_chisq);
            std::printf("%srms_difference = %.6g\n", prefix, s.rms_difference);
            std::printf("%smax_abs_difference = %.6g\n", prefix, s.max_abs_difference);
            std::printf("%sprofiles_compared = %zu\n", prefix, s.profiles_compared);
        };

        for (const std::string& data_file : data_files) {
            const Archive data = registry.load(data_file);
            const ops::ArchiveDifference difference =
                ops::compare_archives(data, reference, options);
            std::printf("# reference: %s\n# data: %s\n# weighted: %s\n",
                        reference_file.c_str(), data_file.c_str(),
                        weighted ? "yes" : "no");
            print_stats("", difference.total);
            if (per_pol) {
                std::printf("# per_pol: ipol reduced_chisq rms_difference "
                            "max_abs_difference profiles_compared\n");
                for (std::size_t ipol = 0; ipol < difference.per_pol.size(); ++ipol) {
                    const auto& s = difference.per_pol[ipol];
                    std::printf("%zu %.6g %.6g %.6g %zu\n", ipol, s.reduced_chisq,
                                s.rms_difference, s.max_abs_difference,
                                s.profiles_compared);
                }
            }
            if (per_chan) {
                std::printf("# per_chan: ichan reduced_chisq rms_difference "
                            "max_abs_difference profiles_compared\n");
                for (std::size_t ichan = 0; ichan < difference.per_chan.size(); ++ichan) {
                    const auto& s = difference.per_chan[ichan];
                    std::printf("%zu %.6g %.6g %.6g %zu\n", ichan, s.reduced_chisq,
                                s.rms_difference, s.max_abs_difference,
                                s.profiles_compared);
                }
            }
        }
    });
}