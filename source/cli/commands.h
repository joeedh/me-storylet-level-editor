#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/** The melevel commands, and what they share. */
namespace melevel::cli {

/** A command line: positional arguments and `--name value` options, in order. */
struct Args {
  std::vector<std::string> positional;
  std::map<std::string, std::string, std::less<>> options;

  std::optional<std::string> option(std::string_view name) const;
};

/** Prints {"error": {"message": ...}} and returns the exit code 1. */
int printError(std::string_view message);

/** Prints `json`, or with `--out <file>` writes it there and prints where. Exit code 0. */
int printResult(const Args &args, std::string json);

/** "melevel <version>". */
std::string toolVersion();

/** The LE3 game folder (the one holding BioGame): `--game`, else MELEVEL_LE3_DIR. */
std::optional<std::filesystem::path> gameDir(const Args &args);

int version(const Args &args);
int dump(const Args &args);
int resave(const Args &args);

} // namespace melevel::cli
