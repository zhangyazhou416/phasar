#include "phasar/io/codec.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include "internal/log_macros.hpp"
#include "phasar/core/error.hpp"
#include "phasar/io/psrfits_codec.hpp"

namespace phasar::io {

namespace {

std::string to_lower_copy(std::string_view sv) {
    std::string out;
    out.reserve(sv.size());
    for (char c : sv) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

} // namespace

void CodecRegistry::register_codec(std::unique_ptr<ArchiveCodec> codec) {
    if (!codec) {
        PHASAR_THROW(InvalidArgument, "Cannot register null ArchiveCodec");
    }
    const std::string key = to_lower_copy(codec->format_name());
    for (auto& existing : codecs_) {
        if (to_lower_copy(existing->format_name()) == key) {
            PHASAR_LOG_DEBUG("io", "Replacing codec '{}'", codec->format_name());
            existing = std::move(codec);
            return;
        }
    }
    PHASAR_LOG_DEBUG("io", "Registered codec '{}'", codec->format_name());
    codecs_.push_back(std::move(codec));
}

const ArchiveCodec& CodecRegistry::find_reader(const std::filesystem::path& path) const {
    if (!std::filesystem::exists(path)) {
        PHASAR_THROW(FileNotFound, "Archive file not found: {}", path.string());
    }
    for (const auto& codec : codecs_) {
        if (codec->can_read(path)) {
            return *codec;
        }
    }
    PHASAR_THROW(UnsupportedFormat, "No registered codec can read file: {}", path.string());
}

const ArchiveCodec& CodecRegistry::find_by_name(std::string_view format) const {
    const std::string key = to_lower_copy(format);
    for (const auto& codec : codecs_) {
        if (to_lower_copy(codec->format_name()) == key) {
            return *codec;
        }
    }
    PHASAR_THROW(UnsupportedFormat, "Unknown archive format: '{}'", format);
}

std::vector<std::string_view> CodecRegistry::registered_formats() const {
    std::vector<std::string_view> names;
    names.reserve(codecs_.size());
    for (const auto& codec : codecs_) {
        names.push_back(codec->format_name());
    }
    return names;
}

Archive CodecRegistry::load(const std::filesystem::path& path, const ReadOptions& opt) const {
    const ArchiveCodec& codec = find_reader(path);
    PHASAR_LOG_DEBUG("io", "Reading '{}' with codec '{}'", path.string(), codec.format_name());
    return codec.read(path, opt);
}

void CodecRegistry::save(const Archive& arch, const std::filesystem::path& path,
                         std::string_view format, const WriteOptions& opt) const {
    find_by_name(format).write(arch, path, opt);
}

CodecRegistry CodecRegistry::create_default() {
    CodecRegistry reg;
    reg.register_codec(std::make_unique<PsrfitsCodec>());
    return reg;
}

Archive load_archive(const std::filesystem::path& path, const ReadOptions& opt) {
    static const CodecRegistry kDefault = CodecRegistry::create_default();
    return kDefault.load(path, opt);
}

void save_archive(const Archive& arch, const std::filesystem::path& path, const WriteOptions& opt) {
    static const CodecRegistry kDefault = CodecRegistry::create_default();
    kDefault.save(arch, path, "psrfits", opt);
}

} // namespace phasar::io
