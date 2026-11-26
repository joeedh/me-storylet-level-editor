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

} // namespace ue3
