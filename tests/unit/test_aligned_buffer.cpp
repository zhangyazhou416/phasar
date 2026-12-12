#include <cstdint>

#include <catch2/catch_test_macros.hpp>

#include "phasar/core/aligned_buffer.hpp"

using phasar::AlignedBuffer;

TEST_CASE("AlignedBuffer guarantees 64-byte alignment and value semantics", "[core][memory]") {
    AlignedBuffer<float, 64> buf(1025, 3.5f);
    REQUIRE(buf.size() == 1025);
    REQUIRE(!buf.empty());
    REQUIRE(reinterpret_cast<std::uintptr_t>(buf.data()) % 64 == 0);
    REQUIRE(buf[0] == 3.5f);
    REQUIRE(buf[1024] == 3.5f);

    SECTION("Copy produces independent aligned storage") {
        AlignedBuffer<float, 64> copy = buf;
        REQUIRE(copy.data() != buf.data());
        REQUIRE(reinterpret_cast<std::uintptr_t>(copy.data()) % 64 == 0);
        copy[10] = 99.0f;
        REQUIRE(buf[10] == 3.5f);
    }

    SECTION("Move transfers ownership without reallocation") {
        float* original_ptr = buf.data();
        AlignedBuffer<float, 64> moved = std::move(buf);
        REQUIRE(moved.data() == original_ptr);
        REQUIRE(moved.size() == 1025);
        REQUIRE(buf.empty());
        REQUIRE(buf.data() == nullptr);
    }

    SECTION("Resize preserves prefix and fills tail") {
        buf[0] = 42.0f;
        buf.resize(2048, -1.0f);
        REQUIRE(buf.size() == 2048);
        REQUIRE(reinterpret_cast<std::uintptr_t>(buf.data()) % 64 == 0);
        REQUIRE(buf[0] == 42.0f);
        REQUIRE(buf[1024] == 3.5f);
        REQUIRE(buf[1025] == -1.0f);
        REQUIRE(buf[2047] == -1.0f);
    }

    SECTION("Clear releases memory cleanly") {
        buf.clear();
        REQUIRE(buf.empty());
        REQUIRE(buf.data() == nullptr);
    }
}
