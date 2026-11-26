#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ue3 {

/** Latin-1 bytes as UTF-8. Every byte is a code point, so this can't fail. */
std::string latin1ToUtf8(std::span<const uint8_t> bytes);

/**
 * UTF-16LE code units as UTF-8, appended to `out`. False for an unpaired surrogate or an
 * odd byte count, since the text then can't be written back unchanged.
 */
bool utf16leToUtf8(std::span<const uint8_t> bytes, std::string &out);

/**
 * UTF-8 as Latin-1 bytes, appended to `out`. False, with `out` unchanged, for invalid UTF-8
 * or a code point above U+00FF.
 */
bool utf8ToLatin1(std::string_view text, std::vector<uint8_t> &out);

/** UTF-8 as UTF-16LE code units, appended to `out`. False, with `out` unchanged, for invalid UTF-8. */
bool utf8ToUtf16le(std::string_view text, std::vector<uint8_t> &out);

} // namespace ue3
