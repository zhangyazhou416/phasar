#include <string>

#include <catch2/catch_test_macros.hpp>

#include "phasar/core/extension.hpp"

namespace {

class DummyExtension final : public phasar::Extension {
public:
    explicit DummyExtension(int v, std::string tag) : value(v), label(std::move(tag)) {}

    std::string_view name() const noexcept override { return "DummyExtension"; }
    std::unique_ptr<phasar::Extension> clone() const override {
        return std::make_unique<DummyExtension>(*this);
    }

    int         value = 0;
    std::string label;
};

class OtherExtension final : public phasar::Extension {
public:
    std::string_view name() const noexcept override { return "OtherExtension"; }
    std::unique_ptr<phasar::Extension> clone() const override {
        return std::make_unique<OtherExtension>(*this);
    }
};

} // namespace

TEST_CASE("ExtensionStore supports typed lookup, replacement, and deep-copy", "[core][extension]") {
    phasar::ExtensionStore store;
    REQUIRE(store.empty());

    auto& ext = store.emplace<DummyExtension>(7, "alpha");
    REQUIRE(ext.value == 7);
    REQUIRE(store.has<DummyExtension>());
    REQUIRE(!store.has<OtherExtension>());
    REQUIRE(store.size() == 1);

    // Replace existing type
    store.emplace<DummyExtension>(42, "beta");
    REQUIRE(store.size() == 1);
    REQUIRE(store.get<DummyExtension>()->value == 42);
    REQUIRE(store.get<DummyExtension>()->label == "beta");

    // Deep-copy preserves value independence
    phasar::ExtensionStore copy = store;
    REQUIRE(copy.has<DummyExtension>());
    copy.get<DummyExtension>()->value = 999;
    REQUIRE(store.get<DummyExtension>()->value == 42);

    // Erase
    REQUIRE(store.erase<DummyExtension>());
    REQUIRE(!store.has<DummyExtension>());
    REQUIRE(store.empty());
}
