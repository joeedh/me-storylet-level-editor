#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

/** The melevel commands, and what they share. */
namespace melevel::cli {

/**
 * A command line: positional arguments, `--name value` options, and the flags that take no
 * value (`kFlags` in main.cc).
 */
struct Args {
  std::vector<std::string> positional;
  std::map<std::string, std::string, std::less<>> options;
  std::set<std::string, std::less<>> flags;

  std::optional<std::string> option(std::string_view name) const;
  bool flag(std::string_view name) const { return flags.find(name) != flags.end(); }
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
int addConversation(const Args &args);
int buildConversations(const Args &args);
int compare(const Args &args);
int dump(const Args &args);
int offsets(const Args &args);
int replay(const Args &args);
int reserialise(const Args &args);
int resave(const Args &args);
int resaveTlk(const Args &args);
int writeStrings(const Args &args);

} // namespace melevel::cli
