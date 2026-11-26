#include "ue3/values.h"

namespace ue3::values {

namespace {

bool sameText(std::string_view a, std::string_view b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (size_t i = 0; i < a.size(); i++) {
    char x = a[i], y = b[i];
    x = (x >= 'A' && x <= 'Z') ? char(x - 'A' + 'a') : x;
    y = (y >= 'A' && y <= 'Z') ? char(y - 'A' + 'a') : y;
    if (x != y) {
      return false;
    }
  }
  return true;
}

Value scalar(ValueKind kind, int32_t i)
{
  Value v;
  v.kind = kind;
  v.i = i;
  return v;
}

} // namespace

Value intValue(int32_t v) { return scalar(ValueKind::Int, v); }
Value boolValue(bool v) { return scalar(ValueKind::Bool, v ? 1 : 0); }
Value stringRefValue(int32_t v) { return scalar(ValueKind::StringRef, v); }
Value objectValue(ObjectIndex v) { return scalar(ValueKind::Object, v); }

Value floatValue(float v)
{
  Value out;
  out.kind = ValueKind::Float;
  out.f = v;
  return out;
}

Value strValue(std::string text, bool utf16)
{
  Value out;
  out.kind = ValueKind::Str;
  // An empty string is recorded with no characters, whatever its encoding.
  out.str = FString{std::move(text), utf16};
  out.str.utf16 = utf16 && !out.str.text.empty();
  return out;
}

Value nameValue(NameRef v)
{
  Value out;
  out.kind = ValueKind::Name;
  out.name = v;
  return out;
}

Value enumValue(NameRef v)
{
  Value out;
  out.kind = ValueKind::Enum;
  out.name = v;
  return out;
}

Value structValue(std::string structName, std::vector<Property> members)
{
  Value out;
  out.kind = ValueKind::Struct;
  out.structName = std::move(structName);
  out.props = std::move(members);
  return out;
}

Value arrayValue(std::vector<Value> items)
{
  Value out;
  out.kind = ValueKind::Array;
  out.items = std::move(items);
  return out;
}

Property prop(std::string name, Value v, int32_t arrayIndex)
{
  Property p;
  p.name = std::move(name);
  p.arrayIndex = arrayIndex;
  p.value = std::move(v);
  return p;
}

Property *find(std::vector<Property> &props, std::string_view name)
{
  for (Property &p : props) {
    if (p.arrayIndex == 0 && p.type != "None" && sameText(p.name, name)) {
      return &p;
    }
  }
  return nullptr;
}

const Property *find(const std::vector<Property> &props, std::string_view name)
{
  return find(const_cast<std::vector<Property> &>(props), name);
}

void set(std::vector<Property> &props, std::string name, Value v)
{
  if (Property *p = find(props, name)) {
    p->value = std::move(v);
    return;
  }
  // Before the list's None, if it has one.
  auto at = props.end();
  if (!props.empty() && props.back().type == "None") {
    at = props.end() - 1;
  }
  props.insert(at, prop(std::move(name), std::move(v)));
}

} // namespace ue3::values
