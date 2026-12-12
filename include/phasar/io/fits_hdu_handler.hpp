#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "phasar/core/archive.hpp"
#include "phasar/core/extension.hpp"

namespace phasar::io {

/// Opaque CFITSIO context handle so public headers never depend on <fitsio.h>.
struct FitsContext;

/// Lossless in-memory copy of an unparsed FITS extension HDU.
struct RawFitsHdu {
    std::string               extname;
    std::vector<std::uint8_t> fits_bytes;  // Complete single-HDU FITS image via CFITSIO memfile
};

/// Archive extension storing preserved unknown PSRFITS HDUs for lossless round-trip I/O.
class RawFitsHduExtension final : public Extension {
public:
    std::string_view name() const noexcept override { return "RawFitsHdu"; }
    std::unique_ptr<Extension> clone() const override {
        return std::make_unique<RawFitsHduExtension>(*this);
    }

    std::vector<RawFitsHdu> hdus;
};

/// Pluggable PSRFITS extension-HDU handler interface.
/// Implement and register on PsrfitsCodec to add support for tables such as
/// FEEDPAR, FLUX_CAL, BANDPASS, COHDDISP, etc., without editing PsrfitsCodec.
class FitsHduHandler {
public:
    virtual ~FitsHduHandler() = default;

    /// Uppercase FITS EXTNAME handled (e.g. "HISTORY", "PSRPARAM", "FEEDPAR").
    virtual std::string_view extname() const noexcept = 0;

    /// Read extension data from the currently selected HDU into Archive.
    virtual void read(FitsContext& ctx, Archive& arch) const = 0;

    /// Whether Archive contains data that should be written by this handler.
    virtual bool can_write(const Archive& arch) const = 0;

    /// Append this extension HDU to the open output FITS file.
    virtual void write(FitsContext& ctx, const Archive& arch) const = 0;
};

} // namespace phasar::io
