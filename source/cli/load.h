#pragma once

#include "cli/commands.h"

#include "ue3/oodle.h"
#include "ue3/package.h"
#include "ue3/result.h"

#include <filesystem>
#include <optional>
#include <string>

namespace melevel::cli {

/** A package read from the command line, with the game folder and Oodle if known. */
struct LoadedPackage {
  std::filesystem::path path;
  size_t fileSize = 0;
  std::string sha256;
  std::optional<std::filesystem::path> game;
  std::optional<ue3::Oodle> oodle;
  ue3::Package package;
};

/** The command-line argument as a path. */
std::filesystem::path argPath(const std::string &arg);

/**
 * Reads the package at `arg`. The game folder (`--game`, else MELEVEL_LE3_DIR) is optional;
 * without it Oodle isn't loaded, so a compressed package fails, saying so.
 */
ue3::Result<LoadedPackage> loadPackage(const Args &args, const std::string &arg);

/**
 * Why `output` mustn't be written, or nothing if it may: it is `input` itself, or it is
 * inside a game install (any folder above it holds both `BioGame` and `Binaries`).
 */
std::optional<std::string> refuseOutput(const std::filesystem::path &output,
                                        const std::filesystem::path &input);

} // namespace melevel::cli
