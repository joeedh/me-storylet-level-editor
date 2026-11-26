#include "ue3/properties.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace ue3 {

namespace {

/** Reads one export's tagged lists, with the schema of whatever owns each list. */
class PropertyReader {
public:
  PropertyReader(const Package &p, std::span<const uint8_t> data, bool keepTransients)
      : p_(p), r_(data), keepTransients_(keepTransients)
  {
  }

  ByteReader &reader() { return r_; }

  Status taggedList(const StructDef *owner, std::vector<Property> &out);

private:
  Status tag(const StructDef *owner, Property &prop);
  Status structValue(const StructDef *def, bool binary, Value &v);
  Status binaryMembers(const StructDef *def, std::vector<Property> &out);
  Status element(const PropDef &inner, bool inBinary, Value &v);
  Status binaryMember(const PropDef &def, Property &prop);

  std::string text(NameRef n) const { return p_.nameText(n); }
  std::string here() const { return "at " + std::to_string(r_.pos()); }
  Status readerStatus(const std::string &what) const
  {
    return r_.failed() ? Status(Error(r_.status().error()).within(what)) : Status();
  }

  NameRef nameRef()
  {
    NameRef n;
    n.index = r_.i32();
    n.number = r_.i32();
    return n;
  }

  const Package &p_;
  ByteReader r_;
  bool keepTransients_;
};

bool validName(const Package &p, NameRef n)
{
  return n.index >= 0 && size_t(n.index) < p.names.size();
}

Status PropertyReader::taggedList(const StructDef *owner, std::vector<Property> &out)
{
  for (;;) {
    Property prop;
    prop.at = uint32_t(r_.pos());
    prop.nameRef = nameRef();
    UE3_TRY(readerStatus("a tag"));
    if (!validName(p_, prop.nameRef)) {
      return Error("a tag at " + std::to_string(prop.at) + " names index " +
                   std::to_string(prop.nameRef.index) + ", outside the name table");
    }
    prop.name = text(prop.nameRef);
    if (p_.names[size_t(prop.nameRef.index)].text == "None") {
      prop.type = "None";
      prop.valueAt = uint32_t(r_.pos());
      out.push_back(std::move(prop));
      return Status();
    }
    Status s = tag(owner, prop);
    if (!s.ok()) {
      return std::move(s).takeError().within(prop.name + " at " + std::to_string(prop.at));
    }
    out.push_back(std::move(prop));
  }
}

Status PropertyReader::tag(const StructDef *owner, Property &prop)
{
  prop.typeRef = nameRef();
  prop.size = r_.i32();
  prop.arrayIndex = r_.i32();
  UE3_TRY(readerStatus("the tag"));
  if (!validName(p_, prop.typeRef) || prop.size < 0) {
    return Error("a malformed tag");
  }
  prop.type = p_.names[size_t(prop.typeRef.index)].text;
  if (prop.type == "StructProperty" || prop.type == "ByteProperty") {
    prop.subRef = nameRef();
  }
  prop.valueAt = uint32_t(r_.pos());
  size_t end = prop.valueAt + size_t(prop.size) + (prop.type == "BoolProperty" ? 1 : 0);
  if (end > r_.size()) {
    return Error("its size, " + std::to_string(prop.size) + ", runs past the export's data");
  }
  const PropDef *def = owner ? owner->find(prop.name) : nullptr;
  Value &v = prop.value;
  v.at = prop.valueAt;
  const std::string &t = prop.type;

  if (t == "IntProperty") {
    v.kind = ValueKind::Int;
    v.i = r_.i32();
  }
  else if (t == "FloatProperty") {
    v.kind = ValueKind::Float;
    uint32_t bits = r_.u32();
    std::memcpy(&v.f, &bits, 4);
  }
  else if (t == "BoolProperty") {
    v.kind = ValueKind::Bool;
    v.i = r_.u8();
  }
  else if (t == "ByteProperty") {
    // Size 1 is a plain byte; an enum's value is a name.
    if (prop.size == 1) {
      v.kind = ValueKind::Byte;
      v.i = r_.u8();
    }
    else {
      v.kind = ValueKind::Enum;
      v.name = nameRef();
    }
  }
  else if (t == "BioMask4Property") {
    v.kind = ValueKind::BioMask4;
    v.i = r_.u8();
  }
  else if (t == "NameProperty") {
    v.kind = ValueKind::Name;
    v.name = nameRef();
  }
  else if (t == "StrProperty") {
    v.kind = ValueKind::Str;
    v.str = r_.fstring();
  }
  else if (t == "StringRefProperty") {
    v.kind = ValueKind::StringRef;
    v.i = r_.i32();
  }
  else if (t == "ObjectProperty" || t == "ComponentProperty" || t == "InterfaceProperty" ||
           t == "ClassProperty") {
    v.kind = ValueKind::Object;
    v.i = r_.i32();
  }
  else if (t == "DelegateProperty") {
    v.kind = ValueKind::Delegate;
    v.i = r_.i32();
    v.name = nameRef();
  }
  else if (t == "StructProperty") {
    if (!def || def->kind != PropKind::Struct) {
      return Error(std::string(owner ? owner->path : "an unknown owner") +
                   " has no struct property by this name");
    }
    if (!def->structDef) {
      return Error("its struct isn't known: " + def->unresolved);
    }
    UE3_TRY(structValue(def->structDef, def->structDef->immutable(), v));
  }
  else if (t == "ArrayProperty") {
    if (!def || def->kind != PropKind::Array || !def->inner) {
      return Error(std::string(owner ? owner->path : "an unknown owner") +
                   " has no array property by this name");
    }
    v.kind = ValueKind::Array;
    int32_t count = r_.i32();
    UE3_TRY(readerStatus("the array's count"));
    if (count < 0 || size_t(count) > r_.size() - r_.pos()) {
      return Error("an array count of " + std::to_string(count));
    }
    const PropDef &inner = *def->inner;
    v.elementKind = inner.kind;
    v.elementType = inner.structDef ? inner.structDef->name : inner.enumName;
    if (inner.kind == PropKind::Byte && inner.enumName.empty()) {
      auto b = r_.bytes(size_t(count));
      v.raw.assign(b.begin(), b.end());
    }
    else {
      for (int32_t k = 0; k < count; k++) {
        Value item;
        Status s = element(inner, false, item);
        if (!s.ok()) {
          return std::move(s).takeError().within("element " + std::to_string(k));
        }
        v.items.push_back(std::move(item));
      }
    }
  }
  else {
    // MapProperty and anything else: kept as bytes.
    v.kind = ValueKind::Raw;
    auto b = r_.bytes(size_t(prop.size));
    v.raw.assign(b.begin(), b.end());
  }
  UE3_TRY(readerStatus("the value"));
  if (r_.pos() != end) {
    return Error("its value took " + std::to_string(r_.pos() - prop.valueAt) +
                 " bytes, where its size says " + std::to_string(prop.size));
  }
  return Status();
}

Status PropertyReader::structValue(const StructDef *def, bool binary, Value &v)
{
  v.kind = ValueKind::Struct;
  v.structName = def->name;
  v.immutable = binary;
  if (binary) {
    return binaryMembers(def, v.props);
  }
  return taggedList(def, v.props);
}

Status PropertyReader::binaryMembers(const StructDef *def, std::vector<Property> &out)
{
  // A struct's own members first, then its parent's.
  for (const StructDef *s = def; s; s = s->super) {
    for (const auto &m : s->members) {
      if (m->transient() && !keepTransients_) {
        continue;
      }
      for (int32_t k = 0; k < (m->arrayDim > 1 ? m->arrayDim : 1); k++) {
        Property prop;
        Status st = binaryMember(*m, prop);
        if (!st.ok()) {
          return std::move(st).takeError().within(def->name + "." + m->name);
        }
        out.push_back(std::move(prop));
      }
    }
  }
  return Status();
}

Status PropertyReader::binaryMember(const PropDef &def, Property &prop)
{
  prop.tagged = false;
  prop.name = def.name;
  prop.type = propKindName(def.kind);
  prop.at = uint32_t(r_.pos());
  prop.valueAt = prop.at;
  return element(def, true, prop.value);
}

Status PropertyReader::element(const PropDef &def, bool inBinary, Value &v)
{
  v.at = uint32_t(r_.pos());
  switch (def.kind) {
  case PropKind::Int:
    v.kind = ValueKind::Int;
    v.i = r_.i32();
    break;
  case PropKind::StringRef:
    v.kind = ValueKind::StringRef;
    v.i = r_.i32();
    break;
  case PropKind::Float: {
    v.kind = ValueKind::Float;
    uint32_t bits = r_.u32();
    std::memcpy(&v.f, &bits, 4);
    break;
  }
  case PropKind::Bool:
    v.kind = ValueKind::Bool;
    v.i = r_.u8();
    break;
  case PropKind::Byte:
    if (def.enumName.empty()) {
      v.kind = ValueKind::Byte;
      v.i = r_.u8();
    }
    else {
      v.kind = ValueKind::Enum;
      v.name = nameRef();
      v.structName = def.enumName;
    }
    break;
  case PropKind::BioMask4:
    v.kind = ValueKind::BioMask4;
    v.i = r_.u8();
    break;
  case PropKind::Name:
    v.kind = ValueKind::Name;
    v.name = nameRef();
    break;
  case PropKind::Str:
    v.kind = ValueKind::Str;
    v.str = r_.fstring();
    break;
  case PropKind::Object:
  case PropKind::Component:
  case PropKind::Interface:
  case PropKind::Class:
    v.kind = ValueKind::Object;
    v.i = r_.i32();
    break;
  case PropKind::Delegate:
    v.kind = ValueKind::Delegate;
    v.i = r_.i32();
    v.name = nameRef();
    break;
  case PropKind::Struct:
    if (!def.structDef) {
      return Error("its struct isn't known: " + def.unresolved);
    }
    // Inside a binary struct every nested struct is binary too.
    UE3_TRY(structValue(def.structDef, inBinary || def.structDef->immutable(), v));
    break;
  case PropKind::Array: {
    if (!inBinary || !def.inner) {
      return Error("an array of arrays");
    }
    v.kind = ValueKind::Array;
    int32_t count = r_.i32();
    UE3_TRY(readerStatus("an array's count"));
    if (count < 0 || size_t(count) > r_.size() - r_.pos()) {
      return Error("an array count of " + std::to_string(count));
    }
    const PropDef &inner = *def.inner;
    v.elementKind = inner.kind;
    v.elementType = inner.structDef ? inner.structDef->name : inner.enumName;
    if (inner.kind == PropKind::Byte && inner.enumName.empty()) {
      auto b = r_.bytes(size_t(count));
      v.raw.assign(b.begin(), b.end());
      break;
    }
    for (int32_t k = 0; k < count; k++) {
      Value item;
      Status s = element(inner, true, item);
      if (!s.ok()) {
        return std::move(s).takeError().within("element " + std::to_string(k));
      }
      v.items.push_back(std::move(item));
    }
    break;
  }
  case PropKind::Map:
    return Error("a map inside a binary struct or an array");
  }
  return readerStatus("the value");
}

/** Whether the export's outer chain holds a class default object. */
bool underDefaultObject(const Package &p, ObjectIndex outer)
{
  for (size_t steps = 0; outer != 0 && steps < 256; steps++) {
    if (outer > 0) {
      const ExportEntry &e = p.exports[size_t(outer) - 1];
      if (e.objectFlags & ObjectFlags::ClassDefaultObject) {
        return true;
      }
      outer = e.outer;
    }
    else {
      const ImportEntry &e = p.imports[size_t(-int64_t(outer)) - 1];
      if (p.names[size_t(e.name.index)].text.rfind("Default__", 0) == 0) {
        return true;
      }
      outer = e.outer;
    }
  }
  return false;
}

/**
 * Where the tagged list starts: after a state frame with the HasStack flag; otherwise
 * after, for a component that isn't a class default, the owner class and, under a default
 * object, a template name; then the NetIndex.
 */
Result<size_t> prefixEnd(const Package &package, size_t i, const StructDef &def)
{
  const ExportEntry &e = package.exports[i];
  bool isDefault = (e.objectFlags & ObjectFlags::ClassDefaultObject) != 0;
  ByteReader r(package.exportData(i));
  if (e.objectFlags & ObjectFlags::HasStack) {
    r.seek(30);
  }
  else {
    if (!isDefault && def.isA("Component")) {
      if (def.isA("DominantDirectionalLightComponent") ||
          def.isA("DominantSpotLightComponent")) {
        int32_t n = r.i32();
        r.bytes(size_t(n < 0 ? 0 : n) * 2);
      }
      r.i32();
      if (underDefaultObject(package, e.outer)) {
        r.bytes(8);
      }
    }
    r.i32();
  }
  if (r.failed()) {
    return Error(r.status().error()).within("the bytes before the properties");
  }
  return r.pos();
}

} // namespace

namespace {

bool sameName(NameRef a, NameRef b)
{
  return a.index == b.index && a.number == b.number;
}

bool sameValue(const Value &a, const Value &b, std::string *where);

bool sameList(const std::vector<Property> &a, const std::vector<Property> &b, bool ordered,
              std::string *where)
{
  auto key = [](const Property &p) {
    std::string k;
    for (char c : p.name) {
      k += (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    }
    return std::make_pair(k, p.arrayIndex);
  };
  std::vector<const Property *> x, y;
  for (const Property &p : a) {
    x.push_back(&p);
  }
  for (const Property &p : b) {
    y.push_back(&p);
  }
  if (!ordered) {
    auto less = [&](const Property *l, const Property *r) { return key(*l) < key(*r); };
    std::stable_sort(x.begin(), x.end(), less);
    std::stable_sort(y.begin(), y.end(), less);
  }
  if (x.size() != y.size()) {
    if (where) {
      *where = std::to_string(x.size()) + " properties, not " + std::to_string(y.size());
    }
    return false;
  }
  for (size_t k = 0; k < x.size(); k++) {
    if (key(*x[k]) != key(*y[k]) || x[k]->type != y[k]->type ||
        !sameValue(x[k]->value, y[k]->value, where)) {
      if (where) {
        *where = x[k]->name + (where->empty() ? "" : "." + *where);
      }
      return false;
    }
  }
  return true;
}

bool sameValue(const Value &a, const Value &b, std::string *where)
{
  if (a.kind != b.kind || a.i != b.i || !sameName(a.name, b.name) || !(a.str == b.str) ||
      a.raw != b.raw || a.items.size() != b.items.size() || a.immutable != b.immutable ||
      a.structName != b.structName) {
    return false;
  }
  if (std::memcmp(&a.f, &b.f, sizeof a.f) != 0) {
    return false;
  }
  for (size_t k = 0; k < a.items.size(); k++) {
    if (!sameValue(a.items[k], b.items[k], where)) {
      if (where) {
        *where = "[" + std::to_string(k) + "]" + (where->empty() ? "" : "." + *where);
      }
      return false;
    }
  }
  return sameList(a.props, b.props, a.immutable, where);
}

} // namespace

bool sameValues(const std::vector<Property> &a, const std::vector<Property> &b,
                std::string *where)
{
  if (where) {
    where->clear();
  }
  return sameList(a, b, false, where);
}

Result<size_t> propertiesStart(const Package &package, size_t i, Schemas &schemas)
{
  if (package.exports[i].classIndex == 0) {
    if (package.exportData(i).size() < 4) {
      return Error("a class's data is shorter than its NetIndex");
    }
    return size_t(4);
  }
  UE3_TRY_ASSIGN(const StructDef *def, schemas.classOfExport(package, i));
  return prefixEnd(package, i, *def);
}

Result<ExportProperties> readExportProperties(const Package &package, size_t i,
                                              Schemas &schemas)
{
  const ExportEntry &e = package.exports[i];
  auto data = package.exportData(i);
  ExportProperties out;
  if (e.classIndex == 0) {
    out.isClass = true;
    out.start = out.end = 4;
    if (data.size() < 4) {
      return Error("a class's data is shorter than its NetIndex");
    }
    return out;
  }
  UE3_TRY_ASSIGN(const StructDef *def, schemas.classOfExport(package, i));
  UE3_TRY_ASSIGN(out.start, prefixEnd(package, i, *def));
  bool isDefault = (e.objectFlags & ObjectFlags::ClassDefaultObject) != 0;
  PropertyReader reader(package, data, isDefault);
  ByteReader &r = reader.reader();
  r.seek(out.start);
  Status s = reader.taggedList(def, out.props);
  if (!s.ok()) {
    return std::move(s).takeError();
  }
  out.end = r.pos();
  return out;
}

} // namespace ue3
