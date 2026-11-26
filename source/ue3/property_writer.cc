#include "ue3/property_writer.h"

#include "ue3/writer.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <set>

namespace ue3 {

namespace {

std::string lower(std::string_view s)
{
  std::string out(s);
  for (char &c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  return out;
}

/**
 * The type a tag records. A ClassProperty or ComponentProperty records itself as an
 * ObjectProperty: those classes reuse their parent's id.
 */
const char *tagType(PropKind kind)
{
  return kind == PropKind::Class || kind == PropKind::Component ? "ObjectProperty"
                                                                 : propKindName(kind);
}

/** Whether a decoded value can be written as a property of `kind`. */
bool fits(ValueKind value, PropKind kind, bool hasEnum)
{
  switch (kind) {
  case PropKind::Int:
    return value == ValueKind::Int;
  case PropKind::Float:
    return value == ValueKind::Float;
  case PropKind::Bool:
    return value == ValueKind::Bool;
  case PropKind::Byte:
    return value == ValueKind::Byte || (hasEnum && value == ValueKind::Enum);
  case PropKind::Name:
    return value == ValueKind::Name;
  case PropKind::Str:
    return value == ValueKind::Str;
  case PropKind::StringRef:
    return value == ValueKind::StringRef;
  case PropKind::Object:
  case PropKind::Component:
  case PropKind::Interface:
  case PropKind::Class:
    return value == ValueKind::Object;
  case PropKind::Delegate:
    return value == ValueKind::Delegate;
  case PropKind::Array:
    return value == ValueKind::Array;
  case PropKind::Struct:
    return value == ValueKind::Struct;
  case PropKind::Map:
    return value == ValueKind::Raw;
  case PropKind::BioMask4:
    return value == ValueKind::BioMask4;
  }
  return false;
}

/** Writes one export's tagged lists, the counterpart of the reader's `PropertyReader`. */
class PropertyWriter {
public:
  PropertyWriter(NameSource &names, bool keepTransients)
      : names_(names), keepTransients_(keepTransients)
  {
  }

  Status taggedList(const StructDef &owner, const std::vector<Property> &props,
                    ByteWriter &w);

private:
  Status tag(const PropDef &def, const Property &prop, ByteWriter &w);
  /**
   * A definition for a property the schema lacks, from its tag: only for a native class
   * (StaticMesh), whose tags alone describe it, and only for a scalar value.
   */
  Result<std::unique_ptr<PropDef>> fromTag(const StructDef &owner, const Property &prop);
  Status binaryMembers(const StructDef &def, const std::vector<Property> &props,
                       ByteWriter &w);
  Status element(const PropDef &def, bool inBinary, const Value &v, ByteWriter &w);
  Status structValue(const StructDef &def, bool binary, const Value &v, ByteWriter &w);

  Status name(std::string_view text, ByteWriter &w)
  {
    std::optional<NameRef> n = names_.name(text);
    if (!n) {
      return Error("the name '" + std::string(text) + "' isn't in the name table");
    }
    nameRef(*n, w);
    return Status();
  }
  static void nameRef(NameRef n, ByteWriter &w)
  {
    w.i32(n.index);
    w.i32(n.number);
  }

  NameSource &names_;
  bool keepTransients_;
  /** The definitions `fromTag` made: their tags are written as they were recorded. */
  std::set<const PropDef *> recorded_;
};

Status PropertyWriter::taggedList(const StructDef &owner, const std::vector<Property> &props,
                                  ByteWriter &w)
{
  // Members in link order: a struct's own, then its parent's, as binary structs are.
  struct Entry {
    size_t order;
    int32_t arrayIndex;
    const PropDef *def;
    const Property *prop;
  };
  std::vector<Entry> entries;
  // Definitions made from the tags of properties the schema lacks.
  std::vector<std::unique_ptr<PropDef>> fromTags;
  for (const Property &prop : props) {
    if (prop.type == "None") {
      continue;
    }
    size_t order = 0;
    const PropDef *def = nullptr;
    for (const StructDef *s = &owner; s && !def; s = s->super) {
      for (const auto &m : s->members) {
        if (lower(m->name) == lower(prop.name)) {
          def = m.get();
          break;
        }
        order++;
      }
    }
    if (!def) {
      UE3_TRY_ASSIGN(std::unique_ptr<PropDef> made, fromTag(owner, prop));
      def = made.get();
      fromTags.push_back(std::move(made));
    }
    if (prop.arrayIndex < 0 || prop.arrayIndex >= std::max(def->arrayDim, 1)) {
      return Error(prop.name + "[" + std::to_string(prop.arrayIndex) +
                   "] is outside its static array of " + std::to_string(def->arrayDim));
    }
    entries.push_back({order, prop.arrayIndex, def, &prop});
  }
  // With no schema order for some, the list keeps the order it was given.
  if (fromTags.empty()) {
    std::stable_sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
      return a.order != b.order ? a.order < b.order : a.arrayIndex < b.arrayIndex;
    });
  }
  for (size_t k = 0; k < entries.size(); k++) {
    for (size_t j = 0; j < k; j++) {
      if (entries[j].def == entries[k].def && entries[j].arrayIndex == entries[k].arrayIndex) {
        return Error(entries[k].prop->name + "[" + std::to_string(entries[k].arrayIndex) +
                     "] is given twice");
      }
    }
  }
  for (const Entry &e : entries) {
    Status s = tag(*e.def, *e.prop, w);
    if (!s.ok()) {
      return std::move(s).takeError().within(e.prop->name);
    }
  }
  return name("None", w);
}

Result<std::unique_ptr<PropDef>> PropertyWriter::fromTag(const StructDef &owner,
                                                         const Property &prop)
{
  PropKind kind;
  if (!owner.nativeOnly || !propKindOf(prop.type, kind) || kind == PropKind::Struct ||
      kind == PropKind::Array || kind == PropKind::Map) {
    return Error(owner.path + " has no property " + prop.name);
  }
  auto def = std::make_unique<PropDef>();
  def->name = prop.name;
  def->kind = kind;
  def->arrayDim = prop.arrayIndex + 1;
  recorded_.insert(def.get());
  return def;
}

Status PropertyWriter::tag(const PropDef &def, const Property &prop, ByteWriter &w)
{
  const Value &v = prop.value;
  bool fromTag = recorded_.count(&def) != 0;
  if (!fits(v.kind, def.kind, fromTag || !def.enumName.empty())) {
    return Error(std::string("its value doesn't fit a ") + propKindName(def.kind));
  }
  UE3_TRY(name(def.name, w));
  UE3_TRY(name(fromTag ? propKindName(def.kind) : tagType(def.kind), w));
  size_t sizeAt = w.pos();
  w.i32(0);
  w.i32(prop.arrayIndex);
  if (def.kind == PropKind::Struct) {
    if (!def.structDef) {
      return Error("its struct isn't known: " + def.unresolved);
    }
    UE3_TRY(name(def.structDef->name, w));
  }
  else if (def.kind == PropKind::Byte && fromTag) {
    nameRef(prop.subRef, w);
  }
  else if (def.kind == PropKind::Byte) {
    UE3_TRY(name(v.kind == ValueKind::Enum ? std::string_view(def.enumName) : "None", w));
  }
  size_t valueAt = w.pos();

  if (def.kind == PropKind::Bool) {
    // The value follows the tag and isn't counted in its size.
    w.u8(uint8_t(v.i));
    return Status();
  }
  if (def.kind == PropKind::Map) {
    w.bytes(v.raw);
  }
  else {
    UE3_TRY(element(def, false, v, w));
  }
  w.patchI32(sizeAt, int32_t(w.pos() - valueAt));
  return Status();
}

Status PropertyWriter::structValue(const StructDef &def, bool binary, const Value &v,
                                   ByteWriter &w)
{
  if (binary) {
    return binaryMembers(def, v.props, w);
  }
  return taggedList(def, v.props, w);
}

Status PropertyWriter::binaryMembers(const StructDef &def, const std::vector<Property> &props,
                                     ByteWriter &w)
{
  // Every member is written, in the order the reader reads them, matched by name and
  // occurrence so that a static array's elements keep their order.
  std::vector<bool> used(props.size(), false);
  for (const StructDef *s = &def; s; s = s->super) {
    for (const auto &m : s->members) {
      if (m->transient() && !keepTransients_) {
        continue;
      }
      for (int32_t k = 0; k < (m->arrayDim > 1 ? m->arrayDim : 1); k++) {
        const Property *found = nullptr;
        for (size_t j = 0; j < props.size(); j++) {
          if (!used[j] && lower(props[j].name) == lower(m->name)) {
            used[j] = true;
            found = &props[j];
            break;
          }
        }
        if (!found) {
          return Error(def.name + " is missing its member " + m->name);
        }
        if (!fits(found->value.kind, m->kind, !m->enumName.empty())) {
          return Error(def.name + "." + m->name + "'s value doesn't fit a " +
                       propKindName(m->kind));
        }
        Status st = element(*m, true, found->value, w);
        if (!st.ok()) {
          return std::move(st).takeError().within(def.name + "." + m->name);
        }
      }
    }
  }
  for (size_t j = 0; j < props.size(); j++) {
    if (!used[j]) {
      return Error(def.name + " has no member " + props[j].name + " to write");
    }
  }
  return Status();
}

Status PropertyWriter::element(const PropDef &def, bool inBinary, const Value &v,
                               ByteWriter &w)
{
  switch (def.kind) {
  case PropKind::Int:
  case PropKind::StringRef:
  case PropKind::Object:
  case PropKind::Component:
  case PropKind::Interface:
  case PropKind::Class:
    w.i32(v.i);
    return Status();
  case PropKind::Float: {
    uint32_t bits = 0;
    std::memcpy(&bits, &v.f, 4);
    w.u32(bits);
    return Status();
  }
  case PropKind::Bool:
  case PropKind::BioMask4:
    w.u8(uint8_t(v.i));
    return Status();
  case PropKind::Byte:
    if (v.kind == ValueKind::Enum) {
      nameRef(v.name, w);
    }
    else {
      w.u8(uint8_t(v.i));
    }
    return Status();
  case PropKind::Name:
    nameRef(v.name, w);
    return Status();
  case PropKind::Str:
    if (!w.fstring(v.str)) {
      return Error("its string can't be encoded as it records");
    }
    return Status();
  case PropKind::Delegate:
    w.i32(v.i);
    nameRef(v.name, w);
    return Status();
  case PropKind::Struct:
    if (!def.structDef) {
      return Error("its struct isn't known: " + def.unresolved);
    }
    if (v.kind != ValueKind::Struct) {
      return Error("its value isn't a struct");
    }
    // Inside a binary struct every nested struct is binary too.
    return structValue(*def.structDef, inBinary || def.structDef->immutable(), v, w);
  case PropKind::Array: {
    if (!def.inner) {
      return Error("its array has no element type");
    }
    if (v.kind != ValueKind::Array) {
      return Error("its value isn't an array");
    }
    const PropDef &inner = *def.inner;
    if (inner.kind == PropKind::Byte && inner.enumName.empty()) {
      w.i32(int32_t(v.raw.size()));
      w.bytes(v.raw);
      return Status();
    }
    w.i32(int32_t(v.items.size()));
    for (size_t k = 0; k < v.items.size(); k++) {
      const Value &item = v.items[k];
      if (inner.kind == PropKind::Array && !inBinary) {
        return Error("an array of arrays");
      }
      if (!fits(item.kind, inner.kind, !inner.enumName.empty())) {
        return Error("element " + std::to_string(k) + " doesn't fit a " +
                     propKindName(inner.kind));
      }
      Status s = element(inner, inBinary, item, w);
      if (!s.ok()) {
        return std::move(s).takeError().within("element " + std::to_string(k));
      }
    }
    return Status();
  }
  case PropKind::Map:
    return Error("a map inside a binary struct or an array");
  }
  return Status();
}

} // namespace

NameIndex::NameIndex(const std::vector<FString> &names)
{
  for (size_t i = 0; i < names.size(); i++) {
    add(names[i].text, int32_t(i));
  }
}

std::optional<int32_t> NameIndex::exact(std::string_view text) const
{
  auto it = byText_.find(lower(text));
  if (it == byText_.end()) {
    return std::nullopt;
  }
  return it->second;
}

void NameIndex::add(std::string_view text, int32_t index)
{
  // The first of two entries differing only in case wins, as the engine's lookup does.
  byText_.emplace(lower(text), index);
}

std::optional<NameRef> NameIndex::find(std::string_view text) const
{
  // "Foo_3" is Foo with number 4, unless the digits have a leading zero.
  size_t us = text.rfind('_');
  if (us != std::string_view::npos && us + 1 < text.size() && us + 11 > text.size() &&
      (text[us + 1] != '0' || us + 2 == text.size())) {
    std::string_view digits = text.substr(us + 1);
    bool allDigits = std::all_of(digits.begin(), digits.end(),
                                 [](char c) { return c >= '0' && c <= '9'; });
    if (allDigits) {
      int64_t n = 0;
      for (char c : digits) {
        n = n * 10 + (c - '0');
      }
      auto it = byText_.find(lower(text.substr(0, us)));
      if (n < INT32_MAX && it != byText_.end()) {
        return NameRef{it->second, int32_t(n + 1)};
      }
    }
  }
  auto it = byText_.find(lower(text));
  if (it == byText_.end()) {
    return std::nullopt;
  }
  return NameRef{it->second, 0};
}

Result<std::vector<uint8_t>> writeTaggedList(NameSource &names, const StructDef &owner,
                                             const std::vector<Property> &props,
                                             bool keepTransients)
{
  ByteWriter w;
  PropertyWriter writer(names, keepTransients);
  UE3_TRY(writer.taggedList(owner, props, w));
  return std::move(w).take();
}

Result<std::vector<uint8_t>> writeExportProperties(const Package &package, size_t i,
                                                   Schemas &schemas, NameSource &names,
                                                   const ExportProperties &read,
                                                   const std::vector<Property> &props)
{
  if (read.isClass) {
    return Error("a class export has no tagged list");
  }
  auto data = package.exportData(i);
  if (read.start > read.end || read.end > data.size()) {
    return Error("the list's bounds lie outside the export's data");
  }
  UE3_TRY_ASSIGN(const StructDef *def, schemas.classOfExport(package, i));
  bool isDefault = (package.exports[i].objectFlags & ObjectFlags::ClassDefaultObject) != 0;
  UE3_TRY_ASSIGN(std::vector<uint8_t> list, writeTaggedList(names, *def, props, isDefault));
  std::vector<uint8_t> out;
  out.reserve(read.start + list.size() + (data.size() - read.end));
  out.insert(out.end(), data.begin(), data.begin() + std::ptrdiff_t(read.start));
  out.insert(out.end(), list.begin(), list.end());
  out.insert(out.end(), data.begin() + std::ptrdiff_t(read.end), data.end());
  return out;
}

} // namespace ue3
