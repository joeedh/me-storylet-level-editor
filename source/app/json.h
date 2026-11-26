#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * A small JSON reader, for the specs this tool takes as input. It keeps an object's keys in
 * order, and a number's text, so that an integer is read exactly.
 */
namespace melevel::app {

class Json {
public:
  enum class Kind : uint8_t { Null, Bool, Number, String, Array, Object };

  /** Parses `text`, which must hold one value and nothing else but whitespace. */
  static ue3::Result<Json> parse(std::string_view text);

  Kind kind() const { return kind_; }
  bool isNull() const { return kind_ == Kind::Null; }

  /** The value as a type, or nothing if it is something else (or out of range). */
  std::optional<bool> boolean() const;
  std::optional<int64_t> integer() const;
  std::optional<double> number() const;
  /** The number rounded once, straight to 32 bits, as a float field is read. */
  std::optional<float> number32() const;
  std::optional<std::string> string() const;

  /** An array's elements; empty for anything else. */
  const std::vector<Json> &items() const { return items_; }
  /** An object's members, in order; empty for anything else. */
  const std::vector<std::pair<std::string, Json>> &members() const { return members_; }
  /** An object's member, or null if it has none by that name (or isn't an object). */
  const Json *find(std::string_view key) const;

private:
  friend class JsonParser;
  Kind kind_ = Kind::Null;
  bool bool_ = false;
  /** A number's text, or a string's value. */
  std::string text_;
  std::vector<Json> items_;
  std::vector<std::pair<std::string, Json>> members_;
};

} // namespace melevel::app
