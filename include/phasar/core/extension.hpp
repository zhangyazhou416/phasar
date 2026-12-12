#pragma once

#include <cstddef>
#include <memory>
#include <string_view>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace phasar {

/// Base class for typed metadata extensions attached to an Archive.
class Extension {
public:
    virtual ~Extension() = default;
    virtual std::string_view name() const noexcept = 0;
    virtual std::unique_ptr<Extension> clone() const = 0;
};

/// Value-semantic, type-indexed container for Archive extensions.
/// Copying an ExtensionStore deep-copies every attached extension via clone().
class ExtensionStore {
public:
    ExtensionStore() = default;
    ~ExtensionStore() = default;

    ExtensionStore(const ExtensionStore& other) {
        items_.reserve(other.items_.size());
        for (const auto& kv : other.items_) {
            items_.emplace(kv.first, kv.second->clone());
        }
    }

    ExtensionStore& operator=(const ExtensionStore& other) {
        if (this != &other) {
            ExtensionStore tmp(other);
            items_.swap(tmp.items_);
        }
        return *this;
    }

    ExtensionStore(ExtensionStore&&) noexcept = default;
    ExtensionStore& operator=(ExtensionStore&&) noexcept = default;

    template <typename T, typename... Args>
    T& emplace(Args&&... args) {
        static_assert(std::is_base_of_v<Extension, T>, "T must derive from phasar::Extension");
        auto ptr = std::make_unique<T>(std::forward<Args>(args)...);
        T& ref   = *ptr;
        items_[std::type_index(typeid(T))] = std::move(ptr);
        return ref;
    }

    template <typename T>
    T* get() noexcept {
        static_assert(std::is_base_of_v<Extension, T>, "T must derive from phasar::Extension");
        auto it = items_.find(std::type_index(typeid(T)));
        return (it != items_.end()) ? static_cast<T*>(it->second.get()) : nullptr;
    }

    template <typename T>
    const T* get() const noexcept {
        static_assert(std::is_base_of_v<Extension, T>, "T must derive from phasar::Extension");
        auto it = items_.find(std::type_index(typeid(T)));
        return (it != items_.end()) ? static_cast<const T*>(it->second.get()) : nullptr;
    }

    template <typename T>
    bool has() const noexcept {
        return get<T>() != nullptr;
    }

    template <typename T>
    bool erase() noexcept {
        return items_.erase(std::type_index(typeid(T))) > 0;
    }

    std::size_t size() const noexcept { return items_.size(); }
    bool        empty() const noexcept { return items_.empty(); }
    void        clear() noexcept { items_.clear(); }

    std::vector<std::string_view> names() const {
        std::vector<std::string_view> out;
        out.reserve(items_.size());
        for (const auto& kv : items_) {
            out.push_back(kv.second->name());
        }
        return out;
    }

private:
    std::unordered_map<std::type_index, std::unique_ptr<Extension>> items_;
};

} // namespace phasar
