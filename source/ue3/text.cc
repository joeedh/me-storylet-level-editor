#include "ue3/text.h"

namespace ue3 {

namespace {
void appendUtf8(uint32_t cp, std::string &out)
{
  if (cp < 0x80) {
    out.push_back(char(cp));
  }
  else if (cp < 0x800) {
    out.push_back(char(0xC0 | (cp >> 6)));
    out.push_back(char(0x80 | (cp & 0x3F)));
  }
  else if (cp < 0x10000) {
    out.push_back(char(0xE0 | (cp >> 12)));
    out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(char(0x80 | (cp & 0x3F)));
  }
  else {
    out.push_back(char(0xF0 | (cp >> 18)));
    out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(char(0x80 | (cp & 0x3F)));
  }
}

/** The code point at `text[i]`, advancing `i`. False for overlong forms, surrogates and the like. */
bool nextCodePoint(std::string_view text, size_t &i, uint32_t &cp)
{
  uint8_t b = uint8_t(text[i]);
  size_t extra = 0;
  if (b >= 0x80) {
    if ((b & 0xE0) == 0xC0) {
      extra = 1;
    }
    else if ((b & 0xF0) == 0xE0) {
      extra = 2;
    }
    else if ((b & 0xF8) == 0xF0) {
      extra = 3;
    }
    else {
      return false;
    }
  }
  if (extra > text.size() - i - 1) {
    return false;
  }
  cp =extra == 0 ? b : extra == 1 ? (b & 0x1F) : extra == 2 ? (b & 0x0F) : (b & 0x07);
  for (size_t k = 1; k <= extra; k++) {
    uint8_t c = uint8_t(text[i + k]);
    if ((c & 0xC0) != 0x80) {
      return false;
    }
    cp = (cp << 6) | (c & 0x3F);
  }
  static constexpr uint32_t kMin[] = {0, 0x80, 0x800, 0x10000};
  if (cp < kMin[extra] || cp > 0x10FFFF || (cp >= 0xD800 && cp < 0xE000)) {
    return false;
  }
  i += extra + 1;
  return true;
}
} // namespace

std::string latin1ToUtf8(std::span<const uint8_t> bytes)
{
  std::string out;
  out.reserve(bytes.size());
  for (uint8_t b : bytes) {
    appendUtf8(b, out);
  }
  return out;
}

bool utf16leToUtf8(std::span<const uint8_t> bytes, std::string &out)
{
  if (bytes.size() % 2 != 0) {
    return false;
  }
  out.reserve(out.size() + bytes.size() / 2);
  for (size_t i = 0; i < bytes.size(); i += 2) {
    uint32_t u = uint32_t(bytes[i] | (bytes[i + 1] << 8));
    if (u >= 0xD800 && u < 0xDC00) {
      if (i + 3 >= bytes.size()) {
        return false;
      }
      uint32_t lo = uint32_t(bytes[i + 2] | (bytes[i + 3] << 8));
      if (lo < 0xDC00 || lo >= 0xE000) {
        return false;
      }
      appendUtf8(0x10000 + ((u - 0xD800) << 10) + (lo - 0xDC00), out);
      i += 2;
    }
    else if (u >= 0xDC00 && u < 0xE000) {
      return false;
    }
    else {
      appendUtf8(u, out);
    }
  }
  return true;
}

bool utf8ToLatin1(std::string_view text, std::vector<uint8_t> &out)
{
  size_t start = out.size();
  for (size_t i = 0; i < text.size();) {
    uint32_t cp = 0;
    if (!nextCodePoint(text, i, cp) || cp > 0xFF) {
      out.resize(start);
      return false;
    }
    out.push_back(uint8_t(cp));
  }
  return true;
}

bool utf8ToUtf16le(std::string_view text, std::vector<uint8_t> &out)
{
  size_t start = out.size();
  auto unit = [&](uint32_t u) {
    out.push_back(uint8_t(u & 0xFF));
    out.push_back(uint8_t(u >> 8));
  };
  for (size_t i = 0; i < text.size();) {
    uint32_t cp = 0;
    if (!nextCodePoint(text, i, cp)) {
      out.resize(start);
      return false;
    }
    if (cp >= 0x10000) {
      unit(0xD800 + ((cp - 0x10000) >> 10));
      unit(0xDC00 + ((cp - 0x10000) & 0x3FF));
    }
    else {
      unit(cp);
    }
  }
  return true;
}

} // namespace ue3
