#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "phasar/core/archive.hpp"

namespace phasar::io {

struct ReadOptions {
    bool                       load_data             = true;  // false = header-only fast read
    bool                       preserve_unknown_hdus = true;  // retain unparsed FITS HDUs
    std::optional<std::size_t> subint_begin;                  // optional subint slice start
    std::optional<std::size_t> subint_count;                  // optional subint slice length
};

struct WriteOptions {
    enum class StorageType { Int16Scaled, Float32 };

    StorageType storage            = StorageType::Int16Scaled;
    bool        overwrite          = false;
    bool        write_unknown_hdus = true;
};

/// Format-level pluggable codec interface (currently PSRFITS; extensible to HDF5, etc.).
class ArchiveCodec {
public:
    virtual ~ArchiveCodec() = default;

    virtual std::string_view format_name() const noexcept = 0;
    virtual bool can_read(const std::filesystem::path& path) const = 0;
    virtual Archive read(const std::filesystem::path& path,
                         const ReadOptions& opt = {}) const = 0;
    virtual void write(const Archive& arch,
                       const std::filesystem::path& path,
                       const WriteOptions& opt = {}) const = 0;
};

/// Registry of archive codecs. create_default() registers PSRFITS only;
/// additional codecs can be plugged in via register_codec().
class CodecRegistry {
public:
    void register_codec(std::unique_ptr<ArchiveCodec> codec);

    const ArchiveCodec& find_reader(const std::filesystem::path& path) const;
    const ArchiveCodec& find_by_name(std::string_view format) const;
    std::vector<std::string_view> registered_formats() const;

    Archive load(const std::filesystem::path& path, const ReadOptions& opt = {}) const;
    void save(const Archive& arch, const std::filesystem::path& path,
              std::string_view format = "psrfits", const WriteOptions& opt = {}) const;

    static CodecRegistry create_default();

private:
    std::vector<std::unique_ptr<ArchiveCodec>> codecs_;
};

/// Convenience helpers using the default codec registry (PSRFITS).
Archive load_archive(const std::filesystem::path& path, const ReadOptions& opt = {});
void    save_archive(const Archive& arch, const std::filesystem::path& path,
                     const WriteOptions& opt = {});

} // namespace phasar::io
