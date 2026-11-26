#pragma once

#include "ue3/reader.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace ue3 {

/** Little-endian writes to a growing byte buffer, the counterpart of `ByteReader`. */
class ByteWriter {
public:
  size_t pos() const { return data_.size(); }
  const std::vector<uint8_t> &data() const { return data_; }
  std::vector<uint8_t> take() && { return std::move(data_); }
  void reserve(size_t n) { data_.reserve(n); }

  void u8(uint8_t v) { data_.push_back(v); }
  void u16(uint16_t v);
  void i32(int32_t v) { u32(uint32_t(v)); }
  void u32(uint32_t v);
  void u64(uint64_t v);
  void bytes(std::span<const uint8_t> b) { data_.insert(data_.end(), b.begin(), b.end()); }

  /**
   * An Unreal string in the encoding it records, with its terminating null, as
   * `ByteReader::fstring` reads it. False, writing nothing, if the text isn't valid UTF-8 or
   * a Latin-1 string holds a code point above U+00FF.
   */
  bool fstring(const FString &s);

  /** Overwrites the four bytes at `at`, which must already have been written. */
  void patchI32(size_t at, int32_t v);

private:
  std::vector<uint8_t> data_;
};

} // namespace ue3
