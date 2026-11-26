#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace ue3 {

/** SHA-256 (FIPS 180-4) of `data`. */
std::array<uint8_t, 32> sha256(std::span<const uint8_t> data);

/** Lower-case hex of `bytes`, with no prefix. */
std::string hexBytes(std::span<const uint8_t> bytes);

} // namespace ue3
