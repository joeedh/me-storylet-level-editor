// The command-line tool. Every command prints one JSON document on stdout: its result,
// or {"error": {"message": ...}} with exit code 1.

#include "cli/commands.h"

#include "ue3/file.h"

#include "coredcc/base/json_writer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <span>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#ifndef MELEVEL_COREDCC_COMMIT
#define MELEVEL_COREDCC_COMMIT "unknown"
#endif

namespace melevel::cli {

namespace {

constexpr const char *kVersion = "0.1.0";

void print(std::string text)
{
  text.push_back('\n');
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
}

struct Command {
  const char *name;
  int (*run)(const Args &);
};

constexpr Command kCommands[] = {
    {"version", version},
    {"add-conversation", addConversation},
    {"build-conversations", buildConversations},
    {"compare", compare},
    {"dump", dump},
    {"offsets", offsets},
    {"replay", replay},
    {"reserialise", reserialise},
    {"resave", resave},
    {"resave-tlk", resaveTlk},
    {"write-strings", writeStrings},
};

/** Options that take no value. */
constexpr std::string_view kFlags[] = {"shift"};

std::string commandList()
{
  std::string s;
  for (const Command &c : kCommands) {
    s += s.empty() ? "" : ", ";
    s += c.name;
  }
  return s;
}

} // namespace

std::optional<std::string> Args::option(std::string_view name) const
{
  auto it = options.find(name);
  if (it == options.end()) {
    return std::nullopt;
  }
  return it->second;
}

int printError(std::string_view message)
{
  coredcc::JsonWriter w;
  w.beginObject().key("error").beginObject().key("message").string(message);
  w.endObject().endObject();
  print(w.take());
  return 1;
}

int printResult(const Args &args, std::string json)
{
  auto out = args.option("out");
  if (!out) {
    print(std::move(json));
    return 0;
  }
  json.push_back('\n');
  std::filesystem::path path(std::u8string(out->begin(), out->end()));
  ue3::Status s = ue3::writeFile(
      path, std::span(reinterpret_cast<const uint8_t *>(json.data()), json.size()));
  if (!s.ok()) {
    return printError(s.error().message());
  }
  coredcc::JsonWriter w;
  w.beginObject().key("out").string(*out).key("bytes").integer(int64_t(json.size()));
  w.endObject();
  print(w.take());
  return 0;
}

std::string toolVersion() { return std::string("melevel ") + kVersion; }

std::optional<std::filesystem::path> gameDir(const Args &args)
{
  if (std::optional<std::string> dir = args.option("game")) {
    return std::filesystem::path(std::u8string(dir->begin(), dir->end()));
  }
#ifdef _WIN32
  wchar_t *env = nullptr;
  size_t len = 0;
  if (_wdupenv_s(&env, &len, L"MELEVEL_LE3_DIR") != 0 || !env) {
    return std::nullopt;
  }
  std::filesystem::path path(env);
  std::free(env);
  return path.empty() ? std::nullopt : std::optional(path);
#else
  const char *env = std::getenv("MELEVEL_LE3_DIR");
  return env && *env ? std::optional(std::filesystem::path(env)) : std::nullopt;
#endif
}

int version(const Args &)
{
  coredcc::JsonWriter w;
  w.beginObject();
  w.key("tool").string("melevel");
  w.key("version").string(kVersion);
  w.key("coredcc").string(MELEVEL_COREDCC_COMMIT);
  w.endObject();
  print(w.take());
  return 0;
}

} // namespace melevel::cli

int main(int argc, char **argv)
{
  using namespace melevel::cli;
#ifdef _WIN32
  // The JSON's bytes exactly, without "\n" turned into "\r\n".
  (void)_setmode(_fileno(stdout), _O_BINARY);
#endif
  if (argc < 2) {
    return printError("usage: melevel <command>; commands: " + commandList());
  }
  std::string_view name = argv[1];
  Args args;
  for (int i = 2; i < argc; i++) {
    std::string_view a = argv[i];
    if (a.size() > 2 && a.substr(0, 2) == "--") {
      std::string_view n = a.substr(2);
      if (std::find(std::begin(kFlags), std::end(kFlags), n) != std::end(kFlags)) {
        args.flags.emplace(n);
        continue;
      }
      if (i + 1 >= argc) {
        return printError("option " + std::string(a) + " needs a value");
      }
      args.options[std::string(a.substr(2))] = argv[++i];
    }
    else {
      args.positional.emplace_back(a);
    }
  }
  for (const Command &c : kCommands) {
    if (name == c.name) {
      return c.run(args);
    }
  }
  return printError("unknown command '" + std::string(name) + "'; commands: " + commandList());
}
