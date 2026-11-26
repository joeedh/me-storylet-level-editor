#pragma once

#include "ue3/result.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace ue3 {

/** An Unreal string as stored: its text in UTF-8, and whether the file held it as UTF-16. */
struct FString {
  std::string text;
  bool utf16 = false;

  bool operator==(const FString &) const = default;
};

/**
 * Little-endian reads from a byte span, with a cursor. The first read past the end, or a
 * malformed string, records an error naming the position; later reads return zeros and
 * keep that first error. Check `status()` after a group of reads.
 */
class ByteReader {
public:
  explicit ByteReader(std::span<const uint8_t> data, size_t pos = 0) : data_(data), pos_(pos)
  {
  }

  size_t pos() const { return pos_; }
  size_t size() const { return data_.size(); }
  bool failed() const { return error_.has_value(); }
  Status status() const { return error_ ? Status(*error_) : Status(); }

  /** Moves the cursor. A position past the end is an error. */
  void seek(size_t pos);

  uint8_t u8();
  uint16_t u16();
  int32_t i32();
  uint32_t u32();
  uint64_t u64();
  /** `n` bytes, or an empty span after an error. */
  std::span<const uint8_t> bytes(size_t n);

  /**
   * An Unreal string: an int32 length, then that many Latin-1 bytes, or for a negative
   * length that many UTF-16 code units. The length counts a terminating null, which must
   * be there and is dropped. 0 is the empty string.
   */
  FString fstring();

  /** Records an error at the current position, unless one is already recorded. */
  void fail(std::string message);

private:
  bool need(size_t n);

  std::span<const uint8_t> data_;
  size_t pos_ = 0;
  std::optional<Error> error_;
};

/** "0x" and `digits` upper-case hex digits. */
std::string hex(uint64_t value, int digits);

} // namespace ue3
