#pragma once

#include "app/json.h"

#include <algorithm>
#include <climits>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

namespace melevel::app {

/** An object's members, read once each, with unknown keys refused. */
class Fields {
public:
  Fields(const Json &object, std::string where) : object_(object), where_(std::move(where)) {}

  ue3::Status checkObject() const
  {
    if (object_.kind() != Json::Kind::Object) {
      return ue3::Error(where_ + " isn't an object");
    }
    return ue3::Status();
  }

  /** Refuses keys other than `known`. */
  ue3::Status only(std::initializer_list<std::string_view> known) const
  {
    for (const auto &[key, value] : object_.members()) {
      if (std::find(known.begin(), known.end(), key) == known.end()) {
        return ue3::Error(where_ + " has an unknown key \"" + key + "\"");
      }
    }
    return ue3::Status();
  }

  /** Refuses keys other than `keys`, and needs every one of them, if only as null. */
  ue3::Status exactly(std::initializer_list<std::string_view> keys) const
  {
    UE3_TRY(only(keys));
    for (std::string_view key : keys) {
      if (!object_.find(key)) {
        return ue3::Error(where_ + " needs \"" + std::string(key) + "\", if only as null");
      }
    }
    return ue3::Status();
  }

  /** Whether the member is there and JSON null. */
  bool isNull(std::string_view key) const
  {
    const Json *v = object_.find(key);
    return v && v->isNull();
  }

  /** The member, or null if it is absent or JSON null. */
  const Json *get(std::string_view key) const
  {
    const Json *v = object_.find(key);
    return v && !v->isNull() ? v : nullptr;
  }

  ue3::Status string(std::string_view key, std::string &out, bool required = true) const
  {
    const Json *v = get(key);
    if (!v) {
      return required ? ue3::Status(ue3::Error(where_ + " needs \"" + std::string(key) + "\""))
                    : ue3::Status();
    }
    auto s = v->string();
    if (!s) {
      return ue3::Error(where() + std::string(key) + " isn't a string");
    }
    out = *s;
    return ue3::Status();
  }

  ue3::Status int32(std::string_view key, int32_t &out) const
  {
    std::optional<int32_t> v;
    UE3_TRY(optionalInt32(key, v));
    if (!v) {
      return ue3::Error(where_ + " needs \"" + std::string(key) + "\"");
    }
    out = *v;
    return ue3::Status();
  }

  ue3::Status optionalInt32(std::string_view key, std::optional<int32_t> &out) const
  {
    const Json *v = get(key);
    if (!v) {
      return ue3::Status();
    }
    auto i = v->integer();
    if (!i || *i < INT32_MIN || *i > INT32_MAX) {
      return ue3::Error(where() + std::string(key) + " isn't a 32-bit integer");
    }
    out = int32_t(*i);
    return ue3::Status();
  }

  ue3::Status float32(std::string_view key, float &out) const
  {
    const Json *v = get(key);
    if (!v) {
      return ue3::Error(where_ + " needs \"" + std::string(key) + "\"");
    }
    auto f = v->number32();
    if (!f) {
      return ue3::Error(where() + std::string(key) + " isn't a number");
    }
    out = *f;
    return ue3::Status();
  }

  ue3::Status boolean(std::string_view key, bool &out) const
  {
    const Json *v = get(key);
    if (!v) {
      return ue3::Status();
    }
    auto b = v->boolean();
    if (!b) {
      return ue3::Error(where() + std::string(key) + " isn't true or false");
    }
    out = *b;
    return ue3::Status();
  }

  const std::string &name() const { return where_; }

private:
  std::string where() const { return where_ + "'s "; }

  const Json &object_;
  std::string where_;
};

} // namespace melevel::app
