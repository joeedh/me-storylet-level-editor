#include "ue3/level.h"

#include "ue3/reader.h"

#include <algorithm>
#include <set>

namespace ue3 {

namespace {

constexpr size_t kActorsCountAt = 4; // after Self

void putI32(std::vector<uint8_t> &out, size_t at, int32_t v)
{
  for (int k = 0; k < 4; k++) {
    out[at + size_t(k)] = uint8_t(uint32_t(v) >> (8 * k));
  }
}

} // namespace

Result<LevelActors> readLevelActors(std::span<const uint8_t> binary)
{
  ByteReader r(binary);
  LevelActors out;
  out.self = r.i32();
  int32_t count = r.i32();
  UE3_TRY(r.status());
  if (count < 0 || size_t(count) > (binary.size() - r.pos()) / 4) {
    return Error("the Level's actor count " + std::to_string(count) +
                 " doesn't fit its binary");
  }
  out.actors.resize(size_t(count));
  for (ObjectIndex &a : out.actors) {
    a = r.i32();
  }
  UE3_TRY(r.status());
  return out;
}

Status appendLevelActors(std::vector<uint8_t> &binary, std::span<const ObjectIndex> actors)
{
  UE3_TRY_ASSIGN(LevelActors level, readLevelActors(binary));
  std::set<ObjectIndex> seen(level.actors.begin(), level.actors.end());
  for (ObjectIndex a : actors) {
    if (a <= 0 || !seen.insert(a).second) {
      return Error("export " + std::to_string(a) +
                   " is already in the Level's actors, or isn't an export");
    }
  }
  size_t end = 8 + 4 * level.actors.size();
  std::vector<uint8_t> added(4 * actors.size());
  for (size_t k = 0; k < actors.size(); k++) {
    putI32(added, 4 * k, actors[k]);
  }
  binary.insert(binary.begin() + std::ptrdiff_t(end), added.begin(), added.end());
  putI32(binary, kActorsCountAt, int32_t(level.actors.size() + actors.size()));
  return Status();
}

} // namespace ue3
