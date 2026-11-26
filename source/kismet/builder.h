#pragma once

#include "ue3/package.h"
#include "ue3/package_builder.h"
#include "ue3/properties.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * Creating Kismet objects in an LE3 package as Legendary Explorer (LEC) does, so that a
 * level built here pairs export by export with one LEC built: the same names, numbers,
 * classes, imports, flags and property values.
 *
 * The rules, from LEC's `SequenceObjectCreator`, `KismetHelper`, `MatineeHelper`,
 * `ExportCreator` and `EntryImporter`:
 *  - A new object's name is numbered one past the highest number any export with that
 *    name has, package-wide (`_0` when there is none).
 *  - Its class is found by name among the imports, then the exports, else imported from
 *    the script package that defines it.
 *  - Its export flags are its outer's; its object flags LoadForClient, LoadForServer and
 *    LoadForEdit, with Transactional on sequence objects and Matinee objects.
 *  - A sequence op's link arrays are copied from the class default objects of its class
 *    and its parents, up to SequenceOp, the first of each found; each link's ExpectedType
 *    class is ensured in the package as above. Empty arrays are dropped. A sequence
 *    variable gets fixed defaults instead.
 *  - ObjInstanceVersion comes from LEC's table, which no package holds.
 */
namespace melevel::kismet {

using ue3::ObjectIndex;

namespace ObjectFlags {
/** LoadForClient, LoadForServer and LoadForEdit: every new export's. */
constexpr uint64_t LoadForAll = 0x0007000000000000ull;
constexpr uint64_t Public = 0x0000000400000000ull;
constexpr uint64_t Transactional = 0x0000000100000000ull;
} // namespace ObjectFlags

constexpr uint32_t kForcedExport = 1;

/** One link of an op's output: the op it fires, and which of that op's inputs. */
struct OutputLink {
  ObjectIndex op = 0;
  int32_t input = 0;
  bool operator==(const OutputLink &) const = default;
};

class KismetBuilder {
public:
  KismetBuilder(ue3::PackageBuilder &package, ue3::Schemas &schemas);

  ue3::PackageBuilder &package() { return package_; }
  ue3::Schemas &schemas() { return schemas_; }

  /** An export's properties, to read or change (`PackageBuilder::properties`). */
  ue3::Result<std::vector<ue3::Property> *> props(ObjectIndex index);
  /** Sets one property of an export, in place or appended. */
  ue3::Status set(ObjectIndex index, std::string name, ue3::Value value);

  // Entries.

  /**
   * The entry at `path`, or a new import of it (LEC's `GetEntryOrAddImport`). With a class,
   * an entry of another class at that path doesn't count. Missing outers are imported as
   * packages first.
   */
  ue3::Result<ObjectIndex> importPath(std::string_view path,
                                      std::optional<std::string_view> className,
                                      std::string_view classPackage = "Core");
  /** A class by name, as LEC's `EnsureClassIsInFile` finds it; else imported from
   *  `definedIn`'s script package. */
  ue3::Result<ObjectIndex> ensureClass(std::string_view className, std::string_view definedIn);
  /** `name` numbered one past the highest number any export with that name has. */
  ue3::NameRef nextIndexedName(std::string_view name);
  /** Appends an export; its export flags are its outer's (an export), or `exportFlags`. */
  ObjectIndex createExport(ue3::NameRef name, ObjectIndex classIndex, ObjectIndex outer,
                           uint64_t objectFlags, std::vector<ue3::Property> props,
                           uint32_t exportFlags = 0);

  // Sequence objects.

  /** The properties a new object of the class at `classPath` starts with. */
  ue3::Result<std::vector<ue3::Property>> sequenceObjectDefaults(std::string_view classPath);
  /** A new object of the class at `classPath` ("Engine.SeqAct_Interp") in `sequence`. */
  ue3::Result<ObjectIndex> createSequenceObject(ObjectIndex sequence,
                                                std::string_view classPath);
  /** The objects of a sequence, in order (`SequenceObjects`, none skipped). */
  ue3::Result<std::vector<ObjectIndex>> sequenceObjects(ObjectIndex sequence);

  /** Which of a node's `InputLinks`, `OutputLinks` or `VariableLinks` has `desc`: the first. */
  ue3::Result<size_t> linkIndex(ObjectIndex node, std::string_view links,
                                std::string_view desc);
  /** Appends a link to `to`'s input `input` on the first output of `from` named `desc`. */
  ue3::Status addOutputLink(ObjectIndex from, std::string_view desc, ObjectIndex to,
                            int32_t input);
  /** Appends `variable` to every variable link of `from` named `desc`. */
  ue3::Status addVariableLink(ObjectIndex from, std::string_view desc, ObjectIndex variable);
  /** A node's outputs, each the links it has. */
  ue3::Result<std::vector<std::vector<OutputLink>>> outputLinks(ObjectIndex node);
  /** Replaces each output's links. Nothing changes if the counts differ, as in LEC. */
  ue3::Status writeOutputLinks(ObjectIndex node,
                               const std::vector<std::vector<OutputLink>> &links);

  /**
   * A struct's default value, as LEC's `getDefaultStructValue` makes it: every member but
   * transient ones, at its type's default and then at the struct's own defaults, with
   * object references imported into the package.
   */
  ue3::Result<ue3::Value> defaultStruct(std::string_view structPath);

  // Matinee.

  /** A new InterpGroup named `groupName` in an InterpData, coloured green as LEC's are. */
  ue3::Result<ObjectIndex> addInterpGroup(ObjectIndex data, std::string_view groupName);
  /** A new track of the class at `classPath` in a group, with no properties. */
  ue3::Result<ObjectIndex> addTrack(ObjectIndex group, std::string_view classPath);

  // Values from other packages.

  /** Maps a non-zero object reference from another package into this one. */
  using ObjectMap = std::function<ue3::Result<ObjectIndex>(ObjectIndex)>;
  /** A value from `from`, with its names found or added here by text. */
  ue3::Result<ue3::Value> translate(const ue3::Package &from, const ue3::Value &value,
                                    const ObjectMap &objects);
  ue3::Result<std::vector<ue3::Property>> translate(const ue3::Package &from,
                                                    const std::vector<ue3::Property> &props,
                                                    const ObjectMap &objects);

  /** The class name of an entry here ("Class" for a class export). */
  std::string classNameOf(ObjectIndex index) const;

private:
  ue3::Result<ue3::Value> memberDefault(const ue3::PropDef &def, int depth);

  ue3::PackageBuilder &package_;
  ue3::Schemas &schemas_;
};

} // namespace melevel::kismet
