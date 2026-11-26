// The properties half of melevel dump, in the shapes me-gamedata-export's dump uses:
// tagged properties with their tag fields, binary struct members with only name, type and
// position, and arrays as "items", "values" or "hex" by element kind.

#include "cli/dump_properties.h"

#include "ue3/properties.h"
#include "ue3/sha256.h"

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace melevel::cli {

namespace {

using coredcc::JsonWriter;
using namespace ue3;

/** A float as its shortest round-trip decimal; NaN and infinities by their bits. */
void floatValue(JsonWriter &w, float f)
{
  if (!std::isfinite(f)) {
    uint32_t bits;
    std::memcpy(&bits, &f, 4);
    char buf[24];
    std::snprintf(buf, sizeof buf, "bits:0x%08X", bits);
    w.string(buf);
    return;
  }
  char buf[32];
  auto res = std::to_chars(buf, buf + sizeof buf, f);
  double d = 0;
  std::from_chars(buf, res.ptr, d);
  w.number(d);
}

void objectRef(JsonWriter &w, const Package &p, int32_t index, const char *valueKey,
               const char *pathKey)
{
  w.key(valueKey).integer(index);
  if (index != 0) {
    w.key(pathKey).string(p.objectPath(index));
  }
}

void writeList(JsonWriter &w, const Package &p, std::span<const uint8_t> data,
               const std::vector<Property> &props);

void arrayItems(JsonWriter &w, const Package &p, std::span<const uint8_t> data, const Value &v)
{
  switch (v.elementKind) {
  case PropKind::Struct:
    w.key("items").beginArray();
    for (const Value &item : v.items) {
      w.beginObject().key("at").integer(item.at).key("props");
      writeList(w, p, data, item.props);
      w.endObject();
    }
    w.endArray();
    return;
  case PropKind::Object:
  case PropKind::Component:
  case PropKind::Interface:
  case PropKind::Class:
    w.key("items").beginArray();
    for (const Value &item : v.items) {
      w.beginObject();
      objectRef(w, p, item.i, "value", "path");
      w.endObject();
    }
    w.endArray();
    return;
  case PropKind::Str:
    w.key("items").beginArray();
    for (const Value &item : v.items) {
      w.beginObject().key("value").string(item.str.text).key("utf16").boolean(item.str.utf16);
      w.endObject();
    }
    w.endArray();
    return;
  case PropKind::Byte:
    if (v.elementType.empty()) {
      w.key("hex").string(hexBytes(v.raw));
      return;
    }
    break;
  default:
    break;
  }
  w.key("values").beginArray();
  for (const Value &item : v.items) {
    switch (item.kind) {
    case ValueKind::Int:
    case ValueKind::StringRef:
      w.integer(item.i);
      break;
    case ValueKind::Float:
      floatValue(w, item.f);
      break;
    case ValueKind::Name:
    case ValueKind::Enum:
      w.string(p.nameText(item.name));
      break;
    case ValueKind::Bool:
      w.boolean(item.i != 0);
      break;
    default:
      w.string("<" + std::string(propKindName(v.elementKind)) + ">");
      break;
    }
  }
  w.endArray();
}

void writeProperty(JsonWriter &w, const Package &p, std::span<const uint8_t> data,
                   const Property &prop)
{
  w.beginObject();
  w.key("name").string(prop.name);
  w.key("type").string(prop.type);
  if (prop.type == "None") {
    w.key("at").integer(prop.at);
    w.endObject();
    return;
  }
  if (prop.tagged) {
    w.key("arrayIndex").integer(prop.arrayIndex);
    w.key("size").integer(prop.size);
  }
  w.key("at").integer(prop.at);
  if (prop.tagged) {
    w.key("valueAt").integer(prop.valueAt);
  }
  const Value &v = prop.value;
  switch (v.kind) {
  case ValueKind::None:
    break;
  case ValueKind::Int:
  case ValueKind::StringRef:
  case ValueKind::BioMask4:
    w.key("value").integer(v.i);
    break;
  case ValueKind::Float:
    w.key("value");
    floatValue(w, v.f);
    break;
  case ValueKind::Bool:
    w.key("value").boolean(v.i != 0);
    if (prop.tagged && v.i > 1) {
      w.key("raw").integer(v.i);
    }
    break;
  case ValueKind::Byte:
    if (prop.tagged) {
      w.key("enum").string(p.nameText(prop.subRef));
    }
    w.key("value").integer(v.i);
    break;
  case ValueKind::Enum:
    w.key("enum").string(prop.tagged ? p.nameText(prop.subRef) : v.structName);
    w.key("value").string(p.nameText(v.name));
    break;
  case ValueKind::Name:
    w.key("value").string(p.nameText(v.name));
    break;
  case ValueKind::Str:
    w.key("value").string(v.str.text);
    w.key("utf16").boolean(v.str.utf16);
    break;
  case ValueKind::Object:
    objectRef(w, p, v.i, "value", "path");
    break;
  case ValueKind::Delegate:
    objectRef(w, p, v.i, "object", "objectPath");
    w.key("function").string(p.nameText(v.name));
    break;
  case ValueKind::Raw:
    w.key("hex").string(hexBytes(v.raw));
    break;
  case ValueKind::Struct:
    w.key("struct").string(v.structName);
    w.key("immutable").boolean(v.immutable);
    w.key("props");
    writeList(w, p, data, v.props);
    break;
  case ValueKind::Array:
    w.key("count").integer(int64_t(v.items.size() + v.raw.size()));
    w.key("elementType").string(v.elementType.empty() ? propKindName(v.elementKind)
                                                      : v.elementType);
    arrayItems(w, p, data, v);
    break;
  }
  w.endObject();
}

void writeList(JsonWriter &w, const Package &p, std::span<const uint8_t> data,
               const std::vector<Property> &props)
{
  w.beginArray();
  for (const Property &prop : props) {
    writeProperty(w, p, data, prop);
  }
  w.endArray();
}

} // namespace

void writeExportProperties(JsonWriter &w, const Package &p, size_t i, Schemas &schemas)
{
  auto data = p.exportData(i);
  auto props = readExportProperties(p, i, schemas);
  if (!props.ok()) {
    w.key("propertiesError").string(props.error().message());
    return;
  }
  const ExportProperties &ep = props.value();
  w.key("propsStart").integer(int64_t(ep.start));
  w.key("preProps").string(hexBytes(data.first(ep.start)));
  ByteReader r(data, ep.start - 4);
  w.key("netIndex").integer(r.i32());
  if (ep.isClass) {
    w.key("properties").string("none: a class has no tagged properties");
  }
  else {
    w.key("properties");
    writeList(w, p, data, ep.props);
  }
  w.key("propsEnd").integer(int64_t(ep.end));
  w.key("binarySize").integer(int64_t(data.size() - ep.end));
}

} // namespace melevel::cli
