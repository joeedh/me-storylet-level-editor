#include "ue3/writer.h"

#include "ue3/text.h"

#include <cstdlib>

namespace ue3 {

void ByteWriter::u16(uint16_t v)
{
  data_.push_back(uint8_t(v));
  data_.push_back(uint8_t(v >> 8));
}

void ByteWriter::u32(uint32_t v)
{
  for (int i = 0; i < 4; i++) {
    data_.push_back(uint8_t(v >> (8 * i)));
  }
}

void ByteWriter::u64(uint64_t v)
{
  u32(uint32_t(v));
  u32(uint32_t(v >> 32));
}

bool ByteWriter::fstring(const FString &s)
{
  std::vector<uint8_t> encoded;
  if (s.utf16) {
    if (!utf8ToUtf16le(s.text, encoded)) {
      return false;
    }
    // A negative length counts UTF-16 code units, the null included.
    i32(-int32_t(encoded.size() / 2 + 1));
    bytes(encoded);
    u16(0);
    return true;
  }
  if (s.text.empty()) {
    i32(0);
    return true;
  }
  if (!utf8ToLatin1(s.text, encoded)) {
    return false;
  }
  i32(int32_t(encoded.size() + 1));
  bytes(encoded);
  u8(0);
  return true;
}

void ByteWriter::patchI32(size_t at, int32_t v)
{
  if (at > data_.size() || data_.size() - at < 4) {
    std::abort();
  }
  for (int i = 0; i < 4; i++) {
    data_[at + size_t(i)] = uint8_t(uint32_t(v) >> (8 * i));
  }
}

} // namespace ue3
