#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace ue3 {

/** The path as UTF-8, for messages. */
std::string pathText(const std::filesystem::path &path);

/** The whole file. */
Result<std::vector<uint8_t>> readFile(const std::filesystem::path &path);

/** Writes `bytes` to `path`, replacing any file there. */
Status writeFile(const std::filesystem::path &path, std::span<const uint8_t> bytes);

} // namespace ue3
