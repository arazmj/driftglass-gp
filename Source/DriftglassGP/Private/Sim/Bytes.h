#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace dg
{
using Bytes = std::vector<std::uint8_t>;

// Explicit little-endian records: no native struct padding, object data or pointers.
struct Writer
{
    Bytes bytes;
    void byte(int n) { bytes.push_back(static_cast<std::uint8_t>(n)); }
    void word(std::uint32_t n)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            byte(static_cast<int>((n >> shift) & 255));
    }
    void number(double value) { word(std::bit_cast<std::uint32_t>(static_cast<float>(value))); }
};

struct Reader
{
    std::span<const std::uint8_t> bytes;
    bool valid = true;
    int byte()
    {
        if (bytes.empty()) { valid = false; return 0; }
        const int value = bytes.front();
        bytes = bytes.subspan(1);
        return value;
    }
    std::uint32_t word()
    {
        std::uint32_t n = 0;
        for (unsigned shift = 0; shift < 32; shift += 8)
            n |= static_cast<std::uint32_t>(byte()) << shift;
        return n;
    }
    double number(double low, double high)
    {
        const double value = std::bit_cast<float>(word());
        if (!std::isfinite(value) || value < low || value > high) valid = false;
        return value;
    }
    bool done() const { return valid && bytes.empty(); }
};
}
