// Reader for JPL SPK (DAF/SPK) planetary ephemerides, with a Chebyshev
// evaluator for type-2 segments.
//
// DAF structure (all values little-endian in "LTL-IEEE" files):
//   - file record (1024 bytes): ND, NI at bytes 8/12, FWARD (first summary
//     record number) at byte 76, LOCFMT at byte 88;
//   - summary records: three doubles NEXT, PREV, NSUM followed by NSUM
//     summaries of SS = ND + (NI+1)/2 doubles; for SPK each summary is
//     [start_et, end_et] plus six int32 packed into three doubles:
//     target, centre, frame, type, first word, last word (words are
//     1-based 8-byte quantities relative to the file start);
//   - each segment holds a Chebyshev polynomial per coordinate.
//
// Type-2 layout variants (both detected at runtime and validated against
// JPL testpo.421):
//   classic:  [INIT, INTLEN, RSIZE, N], epoch table [mid, radius] x N,
//             then coefficients;
//   NIO2SPK:  N records [mid, radius, x[nc], y[nc], z[nc]] followed by the
//             four-word header [INIT, INTLEN, RSIZE, N] at the end.
// In both cases the normalised Chebyshev argument is u = (et - mid)/radius.

#include "phasar/timing/jpl_ephemeris.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"

namespace phasar::timing {

namespace {

constexpr double kSecondsPerDay = 86400.0;
/// ET second zero: 2000-01-01T12:00:00 TDB = JD 2451545.0.
constexpr double kJ2000TdbJd = 2451545.0;

std::int32_t read_i32(const unsigned char* raw, bool swap) {
    unsigned char tmp[4];
    if (swap) {
        for (int i = 0; i < 4; ++i) tmp[i] = raw[3 - i];
    } else {
        for (int i = 0; i < 4; ++i) tmp[i] = raw[i];
    }
    std::int32_t value = 0;
    std::memcpy(&value, tmp, 4);
    return value;
}

double read_f64(const unsigned char* raw, bool swap) {
    unsigned char tmp[8];
    if (swap) {
        for (int i = 0; i < 8; ++i) tmp[i] = raw[7 - i];
    } else {
        for (int i = 0; i < 8; ++i) tmp[i] = raw[i];
    }
    double value = 0.0;
    std::memcpy(&value, tmp, 8);
    return value;
}

/// True when a double holds an exact integer in [lo, hi] (used to tell
/// header words apart from Chebyshev coefficients).
bool is_integral(double value, double lo, double hi) {
    return std::isfinite(value) && value >= lo && value <= hi &&
           std::floor(value) == value;
}

} // namespace

std::unique_ptr<JplEphemeris> JplEphemeris::from_file(const std::filesystem::path& path) {
    std::ifstream probe(path, std::ios::binary);
    if (!probe.is_open()) {
        PHASAR_THROW(IoError, "Cannot open SPK ephemeris '{}'", path.string());
    }
    std::vector<unsigned char> head(1024);
    probe.read(reinterpret_cast<char*>(head.data()), 1024);
    if (!probe || std::memcmp(head.data(), "DAF/SPK", 7) != 0) {
        PHASAR_THROW(UnsupportedFormat,
                     "'{}' is not an SPK ephemeris (missing DAF/SPK id word)",
                     path.string());
    }

    auto ephemeris = std::unique_ptr<JplEphemeris>(new JplEphemeris());
    const std::int32_t nd = read_i32(head.data() + 8, false);
    const std::int32_t ni = read_i32(head.data() + 12, false);
    const std::int32_t fward = read_i32(head.data() + 76, false);
    const std::string locfmt(reinterpret_cast<char*>(head.data() + 88),
                             std::min<std::size_t>(8, head.size() - 88));
    if (nd != 2 || ni != 6) {
        PHASAR_THROW(UnsupportedFormat,
                     "SPK '{}' has unexpected summary shape ND={}, NI={}",
                     path.string(), nd, ni);
    }
    if (locfmt.find("LTL-IEEE") == std::string::npos &&
        locfmt.find("BIG-IEEE") != std::string::npos) {
        ephemeris->swap_bytes_ = true;
    }

    // Walk the summary record chain. Each summary record is 1024 bytes:
    // NEXT, PREV, NSUM then the packed summaries.
    constexpr std::streamoff kRecordBytes = 1024;
    constexpr std::int32_t kSummaryDoubles = 5;  // ND + (NI + 1) / 2
    probe.seekg(0);
    std::int32_t record_number = fward;
    std::size_t guard = 0;
    while (record_number > 0 && guard++ < 10000) {
        probe.seekg(static_cast<std::streamoff>(record_number - 1) * kRecordBytes);
        unsigned char record[24];
        probe.read(reinterpret_cast<char*>(record), 24);
        if (!probe) {
            PHASAR_THROW(IoError, "SPK '{}': failed to read summary record {}",
                         path.string(), record_number);
        }
        const double next = read_f64(record, ephemeris->swap_bytes_);
        const double nsum = read_f64(record + 16, ephemeris->swap_bytes_);
        const int count = static_cast<int>(nsum);
        for (int k = 0; k < count; ++k) {
            unsigned char summary[kSummaryDoubles * 8];
            probe.seekg(static_cast<std::streamoff>(record_number - 1) * kRecordBytes +
                        24 + static_cast<std::streamoff>(k) * kSummaryDoubles * 8);
            probe.read(reinterpret_cast<char*>(summary), sizeof(summary));
            if (!probe) {
                PHASAR_THROW(IoError, "SPK '{}': truncated summary record",
                             path.string());
            }
            Segment seg;
            seg.start_et = read_f64(summary, ephemeris->swap_bytes_);
            seg.end_et   = read_f64(summary + 8, ephemeris->swap_bytes_);
            const unsigned char* ints = summary + 16;
            seg.target = read_i32(ints + 0, ephemeris->swap_bytes_);
            seg.center = read_i32(ints + 4, ephemeris->swap_bytes_);
            // ints + 8 = frame (unused)
            seg.type   = read_i32(ints + 12, ephemeris->swap_bytes_);
            seg.start_word =
                static_cast<std::streamoff>(read_i32(ints + 16, ephemeris->swap_bytes_));
            seg.end_word =
                static_cast<std::streamoff>(read_i32(ints + 20, ephemeris->swap_bytes_));
            ephemeris->segments_.push_back(seg);
        }
        record_number = static_cast<std::int32_t>(next);
    }
    if (ephemeris->segments_.empty()) {
        PHASAR_THROW(UnsupportedFormat, "SPK '{}' contains no segments", path.string());
    }
    ephemeris->start_jd_ = std::numeric_limits<double>::infinity();
    ephemeris->end_jd_   = -std::numeric_limits<double>::infinity();
    for (const Segment& seg : ephemeris->segments_) {
        ephemeris->start_jd_ = std::min(ephemeris->start_jd_,
                                        seg.start_et / kSecondsPerDay + kJ2000TdbJd);
        ephemeris->end_jd_ = std::max(ephemeris->end_jd_,
                                      seg.end_et / kSecondsPerDay + kJ2000TdbJd);
    }
    // Keep a stream open for on-demand segment reads.
    ephemeris->file_.open(path, std::ios::binary);
    if (!ephemeris->file_.is_open()) {
        PHASAR_THROW(IoError, "Cannot reopen SPK ephemeris '{}'", path.string());
    }
    PHASAR_LOG_DEBUG("timing",
                     "SPK '{}': {} segments, TDB JD {:.1f}..{:.1f}, byte order {}",
                     path.filename().string(), ephemeris->segments_.size(),
                     ephemeris->start_jd_, ephemeris->end_jd_,
                     ephemeris->swap_bytes_ ? "big-endian" : "little-endian");
    return ephemeris;
}

const JplEphemeris::Segment* JplEphemeris::find_segment(int target, int center) const {
    for (const Segment& seg : segments_) {
        if (seg.target == target && seg.center == center) {
            return &seg;
        }
    }
    return nullptr;
}

JplState JplEphemeris::evaluate_segment(const Segment& segment, double et) const {
    if (segment.type != 2) {
        PHASAR_THROW(UnsupportedFormat,
                     "SPK segment ({},{}) has type {}; only type 2 "
                     "(Chebyshev position) is supported",
                     segment.target, segment.center, segment.type);
    }
    if (et < segment.start_et || et > segment.end_et) {
        PHASAR_THROW(InvalidArgument,
                     "SPK: ET {:.3f} outside segment ({},{}) coverage "
                     "{:.3f}..{:.3f}",
                     et, segment.target, segment.center, segment.start_et,
                     segment.end_et);
    }

    // Read the first words of the segment to determine the layout.
    // (The file stream is shared and mutable; every read seeks first.)
    auto read_words = [&](std::streamoff word, std::size_t count,
                          std::vector<double>& out) {
        out.resize(count);
        file_.seekg((word - 1) * 8, std::ios::beg);
        std::vector<unsigned char> raw(count * 8);
        file_.read(reinterpret_cast<char*>(raw.data()),
                   static_cast<std::streamsize>(raw.size()));
        if (!file_) {
            PHASAR_THROW(IoError, "SPK: failed to read segment words at {}",
                         static_cast<long long>(word));
        }
        for (std::size_t i = 0; i < count; ++i) {
            out[i] = read_f64(raw.data() + i * 8, swap_bytes_);
        }
    };

    std::vector<double> head_words;
    read_words(segment.start_word, 4, head_words);
    const bool classic_header =
        is_integral(head_words[2], 2.0, 4096.0) &&           // RSIZE
        is_integral(head_words[3], 1.0, 1.0e9) &&            // N
        std::fabs(head_words[1]) > 1.0;                      // INTLEN

    double init_et      = 0.0;
    double interval_sec = 0.0;
    double rsize        = 0.0;
    double n_intervals  = 0.0;
    std::streamoff epochs_word = 0;
    std::streamoff coeff_word  = 0;
    std::vector<double> record;  // NIO layout: the selected record

    if (classic_header) {
        // Classic SPICE layout: header, epoch table, coefficients.
        init_et      = head_words[0];
        interval_sec = head_words[1];
        rsize        = head_words[2];
        n_intervals  = head_words[3];
        epochs_word  = segment.start_word + 4;
        coeff_word   = epochs_word + 2 * static_cast<std::streamoff>(n_intervals);
    } else {
        // NIO2SPK layout: header sits in the last four words of the segment.
        std::vector<double> tail;
        read_words(segment.end_word - 3, 4, tail);
        init_et      = tail[0];
        interval_sec = tail[1];
        rsize        = tail[2];
        n_intervals  = tail[3];
        if (!(interval_sec > 0.0) || !is_integral(rsize, 2.0, 4096.0) ||
            n_intervals < 1.0) {
            PHASAR_THROW(UnsupportedFormat,
                         "SPK segment ({},{}) has an unrecognised type-2 layout",
                         segment.target, segment.center);
        }
    }

    const int    n  = static_cast<int>(n_intervals);
    const int    nc = static_cast<int>((rsize - 2.0) / 3.0);
    if (nc < 1) {
        PHASAR_THROW(UnsupportedFormat,
                     "SPK segment ({},{}) has RSIZE={} (no coefficients)",
                     segment.target, segment.center, rsize);
    }
    int idx = static_cast<int>((et - init_et) / interval_sec);
    idx = std::clamp(idx, 0, n - 1);

    double mid_et = 0.0;
    double radius = 0.0;
    std::vector<double> coefficients(static_cast<std::size_t>(3 * nc));

    if (classic_header) {
        std::vector<double> epochs;
        read_words(epochs_word + 2 * idx, 2, epochs);
        mid_et = epochs[0];
        radius = epochs[1];
        std::vector<double> block;
        read_words(coeff_word + static_cast<std::streamoff>(idx) * nc, nc, block);
        // Component-major: x for all intervals, then y, then z.
        std::copy(block.begin(), block.end(), coefficients.begin());
        read_words(coeff_word + static_cast<std::streamoff>(n) * nc +
                       static_cast<std::streamoff>(idx) * nc,
                   nc, block);
        std::copy(block.begin(), block.end(), coefficients.begin() + nc);
        read_words(coeff_word + 2 * static_cast<std::streamoff>(n) * nc +
                       static_cast<std::streamoff>(idx) * nc,
                   nc, block);
        std::copy(block.begin(), block.end(), coefficients.begin() + 2 * nc);
    } else {
        read_words(segment.start_word + static_cast<std::streamoff>(idx) *
                                            static_cast<std::streamoff>(rsize),
                   static_cast<std::size_t>(rsize), record);
        mid_et = record[0];
        radius = record[1];
        std::copy(record.begin() + 2, record.begin() + 2 + 3 * nc,
                  coefficients.begin());
    }
    if (!(radius > 0.0)) {
        PHASAR_THROW(UnsupportedFormat,
                     "SPK segment ({},{}) has a non-positive Chebyshev radius",
                     segment.target, segment.center);
    }

    // Chebyshev basis and derivative at u = (et - mid)/radius, then the
    // analytic ET derivatives of each coordinate.
    const double u = (et - mid_et) / radius;
    std::vector<double> basis(static_cast<std::size_t>(nc), 0.0);
    std::vector<double> basis_deriv(static_cast<std::size_t>(nc), 0.0);
    basis[0] = 1.0;
    if (nc > 1) {
        basis[1] = u;
        basis_deriv[1] = 1.0;
    }
    for (int k = 2; k < nc; ++k) {
        basis[k] = 2.0 * u * basis[k - 1] - basis[k - 2];
        basis_deriv[k] = 2.0 * u * basis_deriv[k - 1] + 2.0 * basis[k - 1] -
                         basis_deriv[k - 2];
    }

    JplState state;
    for (int c = 0; c < 3; ++c) {
        double position = 0.0;
        double derivative = 0.0;  // km per ET second
        for (int k = 0; k < nc; ++k) {
            const double coefficient = coefficients[static_cast<std::size_t>(c * nc + k)];
            position += coefficient * basis[static_cast<std::size_t>(k)];
            derivative += coefficient * basis_deriv[static_cast<std::size_t>(k)];
        }
        state.position_km[static_cast<std::size_t>(c)] = position;
        state.velocity_km_per_day[static_cast<std::size_t>(c)] =
            derivative / radius * kSecondsPerDay;  // du/det = 1/radius
    }
    return state;
}

JplState JplEphemeris::state_relative_ssb(int naif_id, double et) const {
    if (naif_id == 0) {
        return {};
    }
    const Segment* segment = nullptr;
    for (const Segment& seg : segments_) {
        if (seg.target == naif_id) {
            segment = &seg;
            break;
        }
    }
    if (segment == nullptr) {
        PHASAR_THROW(InvalidArgument, "SPK has no segment for NAIF body {}", naif_id);
    }
    const JplState local = evaluate_segment(*segment, et);
    if (segment->center == 0) {
        return local;
    }
    const JplState parent = state_relative_ssb(segment->center, et);
    JplState total;
    for (int k = 0; k < 3; ++k) {
        total.position_km[k] = local.position_km[k] + parent.position_km[k];
        total.velocity_km_per_day[k] =
            local.velocity_km_per_day[k] + parent.velocity_km_per_day[k];
    }
    return total;
}

std::array<double, 3> JplEphemeris::position_of(JplBody body, double tdb_jd) const {
    return state_of(body, tdb_jd).position_km;
}

JplState JplEphemeris::state_of(JplBody body, double tdb_jd) const {
    if (body == JplBody::Ssb) {
        return {};
    }
    const double et = (tdb_jd - kJ2000TdbJd) * kSecondsPerDay;
    // DE testpo naming: 3 = Earth, 13 = EMB, 10 = Moon (segments 301/399
    // are stored relative to the Earth-Moon barycentre).
    int naif = 0;
    switch (body) {
        case JplBody::Mercury: naif = 1; break;
        case JplBody::Venus:   naif = 2; break;
        case JplBody::Embary:  naif = 3; break;
        case JplBody::Mars:    naif = 4; break;
        case JplBody::Jupiter: naif = 5; break;
        case JplBody::Saturn:  naif = 6; break;
        case JplBody::Uranus:  naif = 7; break;
        case JplBody::Neptune: naif = 8; break;
        case JplBody::Pluto:   naif = 9; break;
        case JplBody::Moon:    naif = 301; break;
        case JplBody::Sun:     naif = 10; break;
        case JplBody::Earth:   naif = 399; break;
        case JplBody::Ssb:     return {};
    }
    return state_relative_ssb(naif, et);
}

} // namespace phasar::timing
