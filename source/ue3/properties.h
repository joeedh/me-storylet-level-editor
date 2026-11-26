#pragma once

#include "ue3/package.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstdint>
#include <string>
#include <vector>

/**
 * Tagged properties: the values at the start of an export's data, after a prefix.
 *
 * A tag is the property's name and type (names), the value's size and the static-array
 * index (int32s), then a struct name for a StructProperty, an enum name for a
 * ByteProperty, and the value. A BoolProperty's 1-byte value follows the tag and isn't
 * counted in its size. The list ends with the name None.
 *
 * Arrays and binary ("immutable") structs carry no tags for their elements, so their
 * layouts come from the schema: the class or struct that owns the list.
 */
namespace ue3 {

struct Property;

enum class ValueKind : uint8_t {
  None,
  Int,
  Float,
  Bool,
  /** A plain byte. */
  Byte,
  /** A byte with an enum, stored as the enumerator's name. */
  Enum,
  Name,
  Str,
  StringRef,
  Object,
  Delegate,
  Array,
  Struct,
  BioMask4,
  /** Bytes this reader doesn't decode (MapProperty). */
  Raw,
};

/** A decoded value. Which fields are set depends on `kind`. */
struct Value {
  ValueKind kind = ValueKind::None;
  /** Where the value starts in the export's data. */
  uint32_t at = 0;
  /** Int, StringRef, Object, a delegate's object, and the raw byte of Bool, Byte, BioMask4. */
  int32_t i = 0;
  float f = 0;
  /** Name, an Enum's value, a delegate's function. */
  NameRef name;
  FString str;

  /** Struct: its type, and whether it is binary. Its members are in `props`. For an Enum
   *  in a binary struct or an array, which have no tag to say it, the enum's name. */
  std::string structName;
  bool immutable = false;
  std::vector<Property> props;

  /** Array: the elements' kind, and their struct or enum, if any. */
  PropKind elementKind = PropKind::Int;
  std::string elementType;
  std::vector<Value> items;
  /** Raw, and an array of plain bytes. */
  std::vector<uint8_t> raw;
};

/** A tagged property, or a member of a binary struct (which has no tag). */
struct Property {
  std::string name;
  /** "IntProperty" and so on, or "None" for the end of a tagged list. */
  std::string type;
  bool tagged = true;
  NameRef nameRef;
  NameRef typeRef;
  int32_t size = 0;
  int32_t arrayIndex = 0;
  /** The struct name of a StructProperty tag, or the enum name of a ByteProperty tag. */
  NameRef subRef;
  /** Where the tag starts, and its value, in the export's data. */
  uint32_t at = 0;
  uint32_t valueAt = 0;
  Value value;
};

/** An export's properties and where they lie in its data. */
struct ExportProperties {
  /** Bytes before the list: a state frame, component fields, the NetIndex. */
  size_t start = 0;
  /** A class export has no tagged list. */
  bool isClass = false;
  /** The list, ending with its None. */
  std::vector<Property> props;
  /** Where the list ends: binary data follows. */
  size_t end = 0;
};

namespace ObjectFlags {
constexpr uint64_t ClassDefaultObject = 0x200;
constexpr uint64_t HasStack = 0x0200000000000000ull;
} // namespace ObjectFlags

/**
 * Whether two lists hold the same values: the same properties, in any order for a tagged
 * list and in order for a binary struct, with equal tag types and values. Where the bytes
 * lie, tag sizes and name references of the tags themselves are ignored; a Name value's
 * reference isn't, since both lists come from one package's table. On a difference,
 * `where` says which property.
 */
bool sameValues(const std::vector<Property> &a, const std::vector<Property> &b,
                std::string *where = nullptr);

/** Reads export `i` (0-based) of `package`. */
Result<ExportProperties> readExportProperties(const Package &package, size_t i,
                                              Schemas &schemas);

/**
 * Where export `i`'s tagged list starts, after its prefix (`ExportProperties::start`),
 * without reading the list. For a class export, which has none, where its data follows
 * the NetIndex.
 */
Result<size_t> propertiesStart(const Package &package, size_t i, Schemas &schemas);

} // namespace ue3
