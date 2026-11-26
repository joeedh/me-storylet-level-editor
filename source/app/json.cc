#include "app/json.h"

#include <charconv>
#include <cmath>

namespace melevel::app {

class JsonParser {
public:
  explicit JsonParser(std::string_view text) : text_(text) {}

  ue3::Result<Json> document()
  {
    Json v;
    UE3_TRY(value(v, 0));
    space();
    if (pos_ != text_.size()) {
      return fail("text after the value");
    }
    return v;
  }

private:
  ue3::Error fail(const std::string &what) const
  {
    return ue3::Error("JSON at " + std::to_string(pos_) + ": " + what);
  }

  void space()
  {
    while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t' ||
                                   text_[pos_] == '\n' || text_[pos_] == '\r')) {
      pos_++;
    }
  }

  bool literal(std::string_view word)
  {
    if (text_.substr(pos_, word.size()) == word) {
      pos_ += word.size();
      return true;
    }
    return false;
  }

  ue3::Status value(Json &v, int depth)
  {
    if (depth > 64) {
      return fail("nested too deeply");
    }
    space();
    if (pos_ >= text_.size()) {
      return fail("the text ends where a value should be");
    }
    char c = text_[pos_];
    if (c == '{') {
      return object(v, depth);
    }
    if (c == '[') {
      return array(v, depth);
    }
    if (c == '"') {
      v.kind_ = Json::Kind::String;
      return string(v.text_);
    }
    if (literal("true")) {
      v.kind_ = Json::Kind::Bool;
      v.bool_ = true;
      return ue3::Status();
    }
    if (literal("false")) {
      v.kind_ = Json::Kind::Bool;
      return ue3::Status();
    }
    if (literal("null")) {
      v.kind_ = Json::Kind::Null;
      return ue3::Status();
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      return number(v);
    }
    return fail(std::string("an unexpected '") + c + "'");
  }

  ue3::Status number(Json &v)
  {
    size_t start = pos_;
    auto digits = [&] {
      size_t from = pos_;
      while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
        pos_++;
      }
      return pos_ > from;
    };
    if (text_[pos_] == '-') {
      pos_++;
    }
    if (!digits()) {
      return fail("a number with no digits");
    }
    if (pos_ < text_.size() && text_[pos_] == '.') {
      pos_++;
      if (!digits()) {
        return fail("a number with no digits after its point");
      }
    }
    if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
      pos_++;
      if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) {
        pos_++;
      }
      if (!digits()) {
        return fail("a number with no exponent digits");
      }
    }
    v.kind_ = Json::Kind::Number;
    v.text_ = std::string(text_.substr(start, pos_ - start));
    return ue3::Status();
  }

  static void utf8(uint32_t cp, std::string &out)
  {
    if (cp < 0x80) {
      out += char(cp);
    }
    else if (cp < 0x800) {
      out += char(0xC0 | (cp >> 6));
      out += char(0x80 | (cp & 0x3F));
    }
    else if (cp < 0x10000) {
      out += char(0xE0 | (cp >> 12));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    }
    else {
      out += char(0xF0 | (cp >> 18));
      out += char(0x80 | ((cp >> 12) & 0x3F));
      out += char(0x80 | ((cp >> 6) & 0x3F));
      out += char(0x80 | (cp & 0x3F));
    }
  }

  bool hex4(uint32_t &out)
  {
    if (pos_ + 4 > text_.size()) {
      return false;
    }
    auto r = std::from_chars(text_.data() + pos_, text_.data() + pos_ + 4, out, 16);
    if (r.ec != std::errc() || r.ptr != text_.data() + pos_ + 4) {
      return false;
    }
    pos_ += 4;
    return true;
  }

  ue3::Status string(std::string &out)
  {
    pos_++; // the opening quote
    for (;;) {
      if (pos_ >= text_.size()) {
        return fail("a string with no closing quote");
      }
      char c = text_[pos_++];
      if (c == '"') {
        return ue3::Status();
      }
      if (uint8_t(c) < 0x20) {
        return fail("a control character in a string");
      }
      if (c != '\\') {
        out += c;
        continue;
      }
      if (pos_ >= text_.size()) {
        return fail("a string ending in a backslash");
      }
      char e = text_[pos_++];
      switch (e) {
      case '"': out += '"'; break;
      case '\\': out += '\\'; break;
      case '/': out += '/'; break;
      case 'b': out += '\b'; break;
      case 'f': out += '\f'; break;
      case 'n': out += '\n'; break;
      case 'r': out += '\r'; break;
      case 't': out += '\t'; break;
      case 'u': {
        uint32_t cp = 0;
        if (!hex4(cp)) {
          return fail("a bad \\u escape");
        }
        // A surrogate pair is one code point.
        if (cp >= 0xD800 && cp < 0xDC00) {
          uint32_t low = 0;
          if (!literal("\\u") || !hex4(low) || low < 0xDC00 || low >= 0xE000) {
            return fail("an unpaired surrogate");
          }
          cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
        }
        else if (cp >= 0xDC00 && cp < 0xE000) {
          return fail("an unpaired surrogate");
        }
        utf8(cp, out);
        break;
      }
      default:
        return fail(std::string("a bad escape '\\") + e + "'");
      }
    }
  }

  ue3::Status array(Json &v, int depth)
  {
    v.kind_ = Json::Kind::Array;
    pos_++;
    space();
    if (literal("]")) {
      return ue3::Status();
    }
    for (;;) {
      Json item;
      UE3_TRY(value(item, depth + 1));
      v.items_.push_back(std::move(item));
      space();
      if (literal("]")) {
        return ue3::Status();
      }
      if (!literal(",")) {
        return fail("expected ',' or ']'");
      }
    }
  }

  ue3::Status object(Json &v, int depth)
  {
    v.kind_ = Json::Kind::Object;
    pos_++;
    space();
    if (literal("}")) {
      return ue3::Status();
    }
    for (;;) {
      space();
      if (pos_ >= text_.size() || text_[pos_] != '"') {
        return fail("expected a key");
      }
      std::string key;
      UE3_TRY(string(key));
      for (const auto &m : v.members_) {
        if (m.first == key) {
          return fail("the key \"" + key + "\" twice");
        }
      }
      space();
      if (!literal(":")) {
        return fail("expected ':'");
      }
      Json item;
      UE3_TRY(value(item, depth + 1));
      v.members_.emplace_back(std::move(key), std::move(item));
      space();
      if (literal("}")) {
        return ue3::Status();
      }
      if (!literal(",")) {
        return fail("expected ',' or '}'");
      }
    }
  }

  std::string_view text_;
  size_t pos_ = 0;
};

ue3::Result<Json> Json::parse(std::string_view text)
{
  return JsonParser(text).document();
}

std::optional<bool> Json::boolean() const
{
  if (kind_ != Kind::Bool) {
    return std::nullopt;
  }
  return bool_;
}

std::optional<int64_t> Json::integer() const
{
  if (kind_ != Kind::Number) {
    return std::nullopt;
  }
  int64_t v = 0;
  auto r = std::from_chars(text_.data(), text_.data() + text_.size(), v);
  if (r.ec != std::errc() || r.ptr != text_.data() + text_.size()) {
    return std::nullopt;
  }
  return v;
}

std::optional<double> Json::number() const
{
  if (kind_ != Kind::Number) {
    return std::nullopt;
  }
  double v = 0;
  auto r = std::from_chars(text_.data(), text_.data() + text_.size(), v);
  if (r.ec != std::errc() || r.ptr != text_.data() + text_.size() || !std::isfinite(v)) {
    return std::nullopt;
  }
  return v;
}

std::optional<float> Json::number32() const
{
  if (kind_ != Kind::Number) {
    return std::nullopt;
  }
  float v = 0;
  auto r = std::from_chars(text_.data(), text_.data() + text_.size(), v);
  if (r.ec != std::errc() || r.ptr != text_.data() + text_.size() || !std::isfinite(v)) {
    return std::nullopt;
  }
  return v;
}

std::optional<std::string> Json::string() const
{
  if (kind_ != Kind::String) {
    return std::nullopt;
  }
  return text_;
}

const Json *Json::find(std::string_view key) const
{
  for (const auto &m : members_) {
    if (m.first == key) {
      return &m.second;
    }
  }
  return nullptr;
}

} // namespace melevel::app
