#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "phasar/io/codec.hpp"
#include "phasar/io/fits_hdu_handler.hpp"

namespace phasar::io {

/// Pure CFITSIO-API PSRFITS reader/writer (no external psrheader.fits template).
/// Built-in HDU handlers: HISTORY, PSRPARAM, POLYCO, T2PREDICT.
/// Additional PSRFITS binary table handlers can be registered via register_hdu_handler().
class PsrfitsCodec final : public ArchiveCodec {
public:
    PsrfitsCodec();
    ~PsrfitsCodec() override;

    PsrfitsCodec(PsrfitsCodec&&) noexcept;
    PsrfitsCodec& operator=(PsrfitsCodec&&) noexcept;

    std::string_view format_name() const noexcept override { return "psrfits"; }
    bool can_read(const std::filesystem::path& path) const override;
    Archive read(const std::filesystem::path& path, const ReadOptions& opt = {}) const override;
    void write(const Archive& arch, const std::filesystem::path& path,
               const WriteOptions& opt = {}) const override;

    /// Register (or replace) a handler for a specific PSRFITS extension EXTNAME.
    void register_hdu_handler(std::unique_ptr<FitsHduHandler> handler);

    /// List currently registered PSRFITS extension EXTNAMEs.
    std::vector<std::string_view> registered_hdu_names() const;

private:
    std::vector<std::unique_ptr<FitsHduHandler>> handlers_;
};

} // namespace phasar::io
