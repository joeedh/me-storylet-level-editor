#pragma once

#include "ue3/package.h"
#include "ue3/result.h"

#include <cstdint>
#include <vector>

/**
 * The edits that turn one package into another, where the second was built from the
 * first the way LEC's builders build mods: names, imports and exports appended, and some
 * exports' data replaced. Nothing is removed or reordered.
 */
namespace ue3 {

struct StoredOffsets;

struct PackageEdits {
  std::vector<FString> names;
  std::vector<ImportEntry> imports;
  struct AddedExport {
    ExportEntry entry;
    std::vector<uint8_t> data;
  };
  std::vector<AddedExport> exports;
  struct ReplacedData {
    size_t index = 0;
    std::vector<uint8_t> data;
  };
  /** Exports of the first package whose data differs, in table order. */
  std::vector<ReplacedData> replaced;
};

/**
 * The edits from `from` to `to`. `fromOffsets` are the offsets stored in `from`'s export
 * data: an export whose data differs only there isn't counted as replaced, since writing
 * sets them anyway.
 *
 * Fails, saying where, unless `from`'s names, imports and export entries come first in
 * `to` unchanged (apart from an export's data size and offset), their dependency lists
 * are equal, and the headers agree apart from counts, offsets and compression.
 */
Result<PackageEdits> diffPackages(const Package &from, const Package &to,
                                  const StoredOffsets &fromOffsets);

} // namespace ue3
