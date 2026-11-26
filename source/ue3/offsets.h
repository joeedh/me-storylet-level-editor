#pragma once

#include "ue3/package.h"
#include "ue3/result.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

/**
 * File offsets stored inside export data. Some classes' binary data (the bytes after the
 * tagged properties) records absolute positions in the uncompressed stream, which go stale
 * when the export's data moves. Each is found by walking the class's own layout (LE3):
 *
 *  - **Bulk data records** (flags, element count, size on disk, offset): the offset is of
 *    the payload, which follows the record unless flag 0x1 says it is in another file.
 *    `Texture2D` has one per mip; `SkeletalMesh` one per LOD (its raw point indices);
 *    `StaticMesh` one in its LOD; `WwiseBank` one, its bank; `WwiseStream` one, when its
 *    audio is stored in the package.
 *  - **`ShaderCache`:** each shader records where it ends, and so does each material shader
 *    map. A vertex shader's vertex factory parameters record where they end too: after the
 *    vertex factory's type name, at a position that depends on the shader type.
 *
 * Every other class must be known to store no offsets, or have no binary data at all;
 * otherwise finding fails, naming the export, so that a write can't leave an offset stale.
 */
namespace ue3 {

class Schemas;

enum class OffsetKind : uint8_t {
  BulkData,
  ShaderEnd,
  VertexFactoryEnd,
  ShaderMapEnd,
};

/** "bulkData", "shaderEnd", "vertexFactoryEnd", "shaderMapEnd". */
const char *offsetKindName(OffsetKind kind);

/**
 * One stored offset: where it is in the export's data, and the position in that data it
 * should point to. Its correct value is the export's data offset plus `target`.
 */
struct StoredOffset {
  OffsetKind kind = OffsetKind::BulkData;
  uint32_t at = 0;
  uint32_t target = 0;
};

/** Every export's stored offsets, by export (0-based), each list in file order. */
struct StoredOffsets {
  std::vector<std::vector<StoredOffset>> exports;

  size_t count() const;
  /** How many stored values aren't the export's data offset plus their target. */
  size_t stale(const Package &package) const;
};

/**
 * Finds the offsets stored in every export of `package`. Where each export's properties
 * end comes from the schemas; for an export whose class they can't resolve, its data must
 * be nothing but a NetIndex and a tagged list.
 */
Result<StoredOffsets> findStoredOffsets(const Package &package, Schemas &schemas);

/**
 * The offsets stored in one export's `data`, of a class listed above. Its binary data
 * starts at `binaryAt`, where the properties end. The shader cache's walk follows its
 * stored ends, which are read relative to `dataOffset`, the export's data offset.
 */
Result<std::vector<StoredOffset>> findClassOffsets(const Package &package,
                                                   std::string_view className,
                                                   std::span<const uint8_t> data,
                                                   size_t binaryAt, int32_t dataOffset);

/** Whether `className` is one whose offsets `findClassOffsets` finds. */
bool storesOffsets(std::string_view className);

/** Whether `className`'s binary data is known to hold no file offsets. */
bool knownFreeOfOffsets(std::string_view className);

} // namespace ue3
