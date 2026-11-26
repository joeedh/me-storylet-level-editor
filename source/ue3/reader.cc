#include "ue3/reader.h"

#include "ue3/text.h"

#include <cstdio>
#include <cstring>

namespace ue3 {

std::string hex(uint64_t value, int digits)
{
  char buf[24];
  std::snprintf(buf, sizeof buf, "0x%0*llX", digits, static_cast<unsigned long long>(value));
  return buf;
}

void ByteReader::fail(std::string message)
{
  if (!error_) {
    error_ = Error(std::move(message)).within("at " + hex(pos_, 8));
  }
}

bool ByteReader::need(size_t n)
{
  if (error_) {
    return false;
  }
  if (n > data_.size() || pos_ > data_.size() - n) {
    fail("reading " + std::to_string(n) + " bytes would pass the end (" +
         std::to_string(data_.size()) + " bytes)");
    return false;
  }
  return true;
}

void ByteReader::seek(size_t pos)
{
  if (error_) {
    return;
  }
  if (pos > data_.size()) {
    fail("seek to " + hex(pos, 8) + " is past the end (" + std::to_string(data_.size()) +
         " bytes)");
    return;
  }
  pos_ = pos;
}

uint8_t ByteReader::u8()
{
  if (!need(1)) {
    return 0;
  }
  return data_[pos_++];
}

uint16_t ByteReader::u16()
{
  if (!need(2)) {
    return 0;
  }
  uint16_t v = uint16_t(data_[pos_] | (data_[pos_ + 1] << 8));
  pos_ += 2;
  return v;
}

uint32_t ByteReader::u32()
{
  if (!need(4)) {
    return 0;
  }
  uint32_t v = uint32_t(data_[pos_]) | (uint32_t(data_[pos_ + 1]) << 8) |
               (uint32_t(data_[pos_ + 2]) << 16) | (uint32_t(data_[pos_ + 3]) << 24);
  pos_ += 4;
  return v;
}

int32_t ByteReader::i32() { return int32_t(u32()); }

uint64_t ByteReader::u64()
{
  uint64_t lo = u32();
  uint64_t hi = u32();
  return lo | (hi << 32);
}

std::span<const uint8_t> ByteReader::bytes(size_t n)
{
  if (!need(n)) {
    return {};
  }
  auto s = data_.subspan(pos_, n);
  pos_ += n;
  return s;
}

FString ByteReader::fstring()
{
  size_t start = pos_;
  int32_t len = i32();
  if (failed() || len == 0) {
    return {};
  }
  if (len > 0) {
    auto raw = bytes(size_t(len));
    if (failed()) {
      return {};
    }
    if (raw.back() != 0) {
      pos_ = start;
      fail("a Latin-1 string of length " + std::to_string(len) + " has no terminating null");
      return {};
    }
    return {latin1ToUtf8(raw.first(raw.size() - 1)), false};
  }
  if (len == INT32_MIN) {
    fail("string length " + std::to_string(len));
    return {};
  }
  size_t units = size_t(-int64_t(len));
  auto raw = bytes(units * 2);
  if (failed()) {
    return {};
  }
  if (raw[raw.size() - 2] != 0 || raw[raw.size() - 1] != 0) {
    pos_ = start;
    fail("a UTF-16 string of length " + std::to_string(units) + " has no terminating null");
    return {};
  }
  std::string text;
  if (!utf16leToUtf8(raw.first(raw.size() - 2), text)) {
    pos_ = start;
    fail("a UTF-16 string isn't valid UTF-16");
    return {};
  }
  return {std::move(text), true};
}

} // namespace ue3
