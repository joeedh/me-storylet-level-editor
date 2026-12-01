#pragma once

#include "ue3/package.h"
#include "ue3/package_diff.h"
#include "ue3/properties.h"
#include "ue3/property_writer.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * Building additions to a package as values, then writing them. A builder works on a copy
 * of the host: names, imports and exports are appended to it at once, so every new object
 * has its index and path from the start, while properties stay values until `finish`
 * writes each list from the schemas. The result is the edits a `PackageEditor` applies.
 */
namespace ue3 {

/** What a new export's data holds before its tagged list. */
struct ExportPrefix {
  int32_t netIndex = 0;
  /**
   * An actor's state frame: Node and StateNode both the export's class, ProbeMask all
   * ones, LatentAction 0, no state stack, and Offset -1 (26 bytes, before the NetIndex).
   * The entry needs `ObjectFlags::HasStack`.
   */
  bool stateFrame = false;
};

/** An edit of an export's binary, the bytes after its tagged list. */
using BinaryEdit = std::function<Status(std::vector<uint8_t> &binary)>;

/** Splits "Foo_3" into "Foo" and number 4, as the engine does; otherwise number 0. */
std::pair<std::string_view, int32_t> splitNumber(std::string_view text);

class PackageBuilder : public NameSource {
public:
  explicit PackageBuilder(const Package &host);

  const Package &host() const { return host_; }
  /** The host with everything added so far (exports' data is the host's until `finish`). */
  const Package &package() const { return work_; }

  /**
   * The reference for a name's text, added to the table if it isn't there. "Foo_3" is "Foo"
   * with number 4, as the engine splits names, unless the digits start with a zero.
   */
  NameRef nameRef(std::string_view text);
  std::optional<NameRef> name(std::string_view text) override { return nameRef(text); }
  /** The reference for `text` as a whole, with number `number`: nothing is split off. */
  NameRef exactName(std::string_view text, int32_t number = 0);

  /** The export or import with this instanced path (any case), or 0. */
  ObjectIndex findExport(std::string_view path) const;
  ObjectIndex findImport(std::string_view path) const;

  ObjectIndex addImport(const ImportEntry &entry);
  /** A new export's entry, to set its flags. Its name and outer mustn't change. */
  ExportEntry &newExport(ObjectIndex index) { return work_.exports.at(size_t(index) - 1); }
  /**
   * Appends an export whose data is `prefix` and the tagged list `props`. Its data size
   * and offset are set when it is written.
   */
  ObjectIndex addExport(const ExportEntry &entry, std::vector<Property> props,
                        ExportPrefix prefix = {});

  /**
   * Edits a host export's binary when `finish` writes it; several edits run in the order
   * given. The bytes before the binary stay as they are, so an export can't have both
   * its properties and its binary edited.
   */
  Status editBinary(ObjectIndex index, BinaryEdit edit);
  /**
   * A new export's binary, written after its tagged list. A stored offset in it (a bulk
   * data record's) is set when the package is written.
   */
  Status setBinary(ObjectIndex index, std::vector<uint8_t> binary);

  /**
   * An export's properties, to read or change: a new export's, or a host export's, which
   * is read on first use and then written again in `finish`.
   */
  Result<std::vector<Property> *> properties(ObjectIndex index, Schemas &schemas);

  /** Writes every list and returns the edits from the host to the result. */
  Result<PackageEdits> finish(Schemas &schemas);

private:
  struct Edited {
    std::vector<Property> props;
    ExportPrefix prefix;
    /** A new export's binary. */
    std::vector<uint8_t> binary;
    /** For a host export, how it was read: its list is replaced in place. */
    std::unique_ptr<ExportProperties> read;
  };

  const Package &host_;
  Package work_;
  NameIndex names_;
  std::map<std::string, ObjectIndex, std::less<>> exportPaths_, importPaths_;
  std::map<size_t, Edited> edited_;
  std::map<size_t, std::vector<BinaryEdit>> binaryEdits_;
};

} // namespace ue3
