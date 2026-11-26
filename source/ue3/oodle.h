#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <filesystem>
#include <span>

namespace ue3 {

/**
 * The game's own Oodle library, loaded at run time. It is never shipped with this tool:
 * LE packages are Oodle-compressed, and the game installs the DLL that reads them.
 */
class Oodle {
public:
  /** `<game dir>/Binaries/Win64/oo2core_8_win64.dll`, where `game dir` holds BioGame. */
  static std::filesystem::path dllIn(const std::filesystem::path &gameDir);

  /** Loads the DLL. It stays loaded for the life of the process. */
  static Result<Oodle> load(const std::filesystem::path &dll);

  /** Decompresses `src` into exactly `dst.size()` bytes. */
  Status decompress(std::span<const uint8_t> src, std::span<uint8_t> dst) const;

private:
  explicit Oodle(void *fn) : decompress_(fn) {}

  void *decompress_ = nullptr;
};

} // namespace ue3
