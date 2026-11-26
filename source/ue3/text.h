#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace ue3 {

/** Latin-1 bytes as UTF-8. Every byte is a code point, so this can't fail. */
std::string latin1ToUtf8(std::span<const uint8_t> bytes);

/**
 * UTF-16LE code units as UTF-8, appended to `out`. False for an unpaired surrogate or an
 * odd byte count, since the text then can't be written back unchanged.
 */
bool utf16leToUtf8(std::span<const uint8_t> bytes, std::string &out);

} // namespace ue3
