#pragma once

#include "ue3/package.h"
#include "ue3/result.h"

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

/**
 * Script schemas: the classes, structs and properties that say how to decode an export's
 * tagged properties. They are read from the packages themselves (the script packages and
 * the package being read), not from a built-in database.
 *
 * Layouts (LE3), after each export's NetIndex and, for non-class fields, an empty tagged
 * list:
 *  - UField: SuperField (index), Next (index).
 *  - UStruct: UField, Children (index), bytecode size, storage size, script bytes.
 *  - UScriptStruct: UStruct, StructFlags (uint32), then defaults as a tagged list.
 *  - UProperty: UField, ArrayDim, PropertyFlags (uint64), Category (name), ArraySizeEnum
 *    (index), RepOffset (uint16, only with the Net flag), then per class: the enum of a
 *    ByteProperty, the class of an object property, the inner property of an array, the
 *    struct of a struct property, and so on.
 * A class export has no tagged list: its UClass data starts right after the NetIndex.
 */
namespace ue3 {

/** What a property holds, from its export's class name. */
enum class PropKind : uint8_t {
  Int,
  Float,
  Bool,
  Byte,
  Name,
  Str,
  StringRef,
  Object,
  Component,
  Interface,
  Class,
  Delegate,
  Array,
  Struct,
  Map,
  BioMask4,
};

/** The tag type name of a kind, such as "IntProperty". */
const char *propKindName(PropKind kind);
/** The kind of a property class name, or false if it isn't one. */
bool propKindOf(std::string_view className, PropKind &kind);

struct StructDef;
/** A property value (`properties.h`), which defaults are read as. */
struct Property;

namespace PropFlags {
constexpr uint64_t Net = 0x20;
constexpr uint64_t Transient = 0x2000;
} // namespace PropFlags

namespace StructFlags {
constexpr uint32_t Immutable = 0x20;
constexpr uint32_t ImmutableWhenCooked = 0x80;
} // namespace StructFlags

/** A property's definition. */
struct PropDef {
  std::string name;
  PropKind kind = PropKind::Int;
  int32_t arrayDim = 1;
  uint64_t flags = 0;
  /** A byte property's enum, "" for a plain byte. */
  std::string enumName;
  /** A struct property's struct; null when it couldn't be resolved (see `unresolved`). */
  const StructDef *structDef = nullptr;
  /** An array's element. */
  std::unique_ptr<PropDef> inner;
  /** Why a reference this definition needs couldn't be resolved, or "". */
  std::string unresolved;

  bool transient() const { return (flags & PropFlags::Transient) != 0; }
};

/** A class or a struct: its own members in chain order, and its parent. */
struct StructDef {
  std::string name;
  /** "Package.Outer.Name", as an import would name it. */
  std::string path;
  bool isClass = false;
  /** Defined in native code only (`Core.Package`, `Engine.StaticMesh`, ...): its tags alone
   *  describe most of its properties. */
  bool nativeOnly = false;
  uint32_t structFlags = 0;
  const StructDef *super = nullptr;
  std::vector<std::unique_ptr<PropDef>> members;
  /** The export that defines it, and its package; null for a native-only class. */
  const Package *package = nullptr;
  ObjectIndex index = 0;
  /** A struct's: where its defaults, a tagged list, start in its export's data. */
  size_t defaultsAt = 0;

  /** Binary rather than tagged: Immutable, or ImmutableWhenCooked (packages are cooked). */
  bool immutable() const
  {
    return (structFlags & (StructFlags::Immutable | StructFlags::ImmutableWhenCooked)) != 0;
  }
  /** The member called `member`, here or in a parent, or null. */
  const PropDef *find(std::string_view member) const;
  /** Whether this class is `name` or derives from it. */
  bool isA(std::string_view name) const;
};

/**
 * The schemas of one game install. Script packages are loaded on first use, from the
 * base game's CookedPCConsole. Definitions are built once and live as long as this.
 */
class Schemas {
public:
  /** `gameDir` holds BioGame. `oodle` reads the compressed script packages. */
  Schemas(std::filesystem::path gameDir, const Oodle *oodle);
  ~Schemas();
  Schemas(const Schemas &) = delete;
  Schemas &operator=(const Schemas &) = delete;

  /**
   * The class or struct that `index` names in `package`: an export there, or an import
   * found by its path in the script packages. The package must outlive this.
   */
  Result<const StructDef *> structAt(const Package &package, ObjectIndex index);

  /** The class of `package`'s export `i` (0-based). An error for a class export itself. */
  Result<const StructDef *> classOfExport(const Package &package, size_t i);

  /** The class or struct with this path ("Engine.SeqVarLink", "SFXGame.BioConversation"). */
  Result<const StructDef *> byPath(std::string_view path);

  /** A struct's defaults, as its script package records them. */
  Result<const std::vector<Property> *> structDefaults(const StructDef &def);
  /**
   * A class's default object (`Default__<class>` in its script package) and its
   * properties. An error for a native-only class, which has none.
   */
  Result<const std::vector<Property> *> classDefaults(const StructDef &def);

  /**
   * The full path of the object `index` names in a script package this loaded:
   * "<package>.<path>" for an export of it, the path itself for an import.
   */
  std::string fullPath(const Package &package, ObjectIndex index) const;

private:
  Result<const StructDef *> build(const Package &package, ObjectIndex exportIndex);
  Result<std::unique_ptr<PropDef>> buildProp(const Package &package, ObjectIndex exportIndex);
  Result<const Package *> scriptPackage(const std::string &name);
  /** A native-only class (Core.Function, Engine.Level, ...), made up on first use. */
  Result<const StructDef *> intrinsic(const std::string &path);
  /** The export with this path (lower case), or 0. */
  ObjectIndex exportByPath(const Package &package, const std::string &lowerPath);

  std::filesystem::path gameDir_;
  const Oodle *oodle_;
  std::map<std::string, std::unique_ptr<Package>, std::less<>> packages_;
  std::map<std::string, std::string, std::less<>> missing_;
  /** Built definitions, by package and export. */
  std::map<std::pair<const Package *, ObjectIndex>, std::unique_ptr<StructDef>> defs_;
  /** Those being built, to stop a cycle. */
  std::map<std::pair<const Package *, ObjectIndex>, bool> building_;
  std::map<const Package *, std::map<std::string, ObjectIndex, std::less<>>> paths_;
  std::map<std::string, std::unique_ptr<StructDef>, std::less<>> intrinsics_;
  std::map<const StructDef *, std::vector<Property>> defaults_;
  /** Each script package's name, as first asked for ("Engine"). */
  std::map<const Package *, std::string> packageNames_;
};

/**
 * Where an export's tagged list ends, without a schema: each tag's size says how far to
 * skip. `pos` is where the list starts in `data`.
 */
Result<size_t> skipTaggedList(const Package &package, std::span<const uint8_t> data, size_t pos);

} // namespace ue3
