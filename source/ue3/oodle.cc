#include "ue3/oodle.h"

#include "ue3/file.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace ue3 {

namespace {
// OodleLZ_Decompress in oo2core_8: source and size, destination and size, fuzz safety,
// CRC check, verbosity, the decoder window base and size, a progress callback and its
// data, decoder memory and its size, and the thread phase (3: do both phases here).
using DecompressFn = intptr_t (*)(const void *, intptr_t, void *, intptr_t, int, int, int,
                                  void *, intptr_t, void *, void *, void *, intptr_t, int);
} // namespace

std::filesystem::path Oodle::dllIn(const std::filesystem::path &gameDir)
{
  return gameDir / "Binaries" / "Win64" / "oo2core_8_win64.dll";
}

Result<Oodle> Oodle::load(const std::filesystem::path &dll)
{
  std::string name = pathText(dll);
#ifdef _WIN32
  HMODULE module = LoadLibraryW(dll.c_str());
  if (!module) {
    return Error("can't load the game's Oodle library " + name + " (error " +
                 std::to_string(GetLastError()) + ")");
  }
  FARPROC fn = GetProcAddress(module, "OodleLZ_Decompress");
  if (!fn) {
    return Error(name + " has no OodleLZ_Decompress");
  }
  return Oodle(reinterpret_cast<void *>(fn));
#else
  return Error("loading " + name + ": Oodle is only loaded on Windows");
#endif
}

Status Oodle::decompress(std::span<const uint8_t> src, std::span<uint8_t> dst) const
{
  auto fn = reinterpret_cast<DecompressFn>(decompress_);
  intptr_t n = fn(src.data(), intptr_t(src.size()), dst.data(), intptr_t(dst.size()), 1, 0,
                  0, nullptr, 0, nullptr, nullptr, nullptr, 0, 3);
  if (n != intptr_t(dst.size())) {
    return Error("Oodle decompressed " + std::to_string(src.size()) + " bytes to " +
                 std::to_string(n) + ", not the " + std::to_string(dst.size()) + " expected");
  }
  return Status();
}

} // namespace ue3
