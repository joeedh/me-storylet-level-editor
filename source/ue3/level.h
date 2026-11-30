#pragma once

#include "ue3/package.h"
#include "ue3/result.h"

#include <cstdint>
#include <span>
#include <vector>

/**
 * The start of an LE3 `Level` export's binary, the bytes after its tagged list: `Self`,
 * the level's own export index, then `Actors`, a count and export indices (LEC
 * `Unreal/BinaryConverters/Level.cs`). Every placed actor is in `Actors`; the game's
 * lookups by tag go through it. The rest of the binary (the URL, the model, physics data,
 * the nav and cover lists) never refers to points of interest, and stays as it is.
 */
namespace ue3 {

struct LevelActors {
  ObjectIndex self = 0;
  /** In the file's order, which isn't sorted. Null entries (0) are kept. */
  std::vector<ObjectIndex> actors;
};

/** Reads `Self` and `Actors` from a Level's binary. */
Result<LevelActors> readLevelActors(std::span<const uint8_t> binary);

/**
 * Appends `actors` to the binary's `Actors`, raising its count. Refuses an actor already
 * in the list, or given twice.
 */
Status appendLevelActors(std::vector<uint8_t> &binary, std::span<const ObjectIndex> actors);

} // namespace ue3
