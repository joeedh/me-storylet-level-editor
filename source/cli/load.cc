#include "cli/load.h"

#include "ue3/file.h"
#include "ue3/sha256.h"

namespace melevel::cli {

namespace fs = std::filesystem;

fs::path argPath(const std::string &arg) { return fs::path(std::u8string(arg.begin(), arg.end())); }

ue3::Result<LoadedPackage> loadPackage(const Args &args, const std::string &arg)
{
  LoadedPackage l;
  l.path = argPath(arg);
  auto file = ue3::readFile(l.path);
  if (!file.ok()) {
    return std::move(file).takeError();
  }
  std::vector<uint8_t> bytes = std::move(file).value();
  l.sha256 = ue3::hexBytes(ue3::sha256(bytes));
  l.fileSize = bytes.size();

  l.game = gameDir(args);
  if (l.game) {
    auto loaded = ue3::Oodle::load(ue3::Oodle::dllIn(*l.game));
    if (!loaded.ok()) {
      return std::move(loaded).takeError();
    }
    l.oodle = std::move(loaded).value();
  }
  auto package = ue3::Package::read(std::move(bytes), l.oodle ? &*l.oodle : nullptr);
  if (!package.ok()) {
    std::string message = package.error().message();
    if (!l.oodle) {
      message += " (a compressed package needs --game, or MELEVEL_LE3_DIR, for Oodle)";
    }
    return ue3::Error(message).within(arg);
  }
  l.package = std::move(package).value();
  return l;
}

std::optional<std::string> refuseOutput(const fs::path &output, const fs::path &input)
{
  std::error_code ec;
  fs::path out = fs::weakly_canonical(fs::absolute(output, ec), ec);
  if (ec) {
    return "can't resolve the output path " + ue3::pathText(output);
  }
  if (fs::exists(out, ec) && fs::equivalent(out, input, ec)) {
    return "the output " + ue3::pathText(output) + " is the input";
  }
  for (fs::path dir = out.parent_path(); !dir.empty(); dir = dir.parent_path()) {
    if (fs::is_directory(dir / "BioGame", ec) && fs::is_directory(dir / "Binaries", ec)) {
      return "the output " + ue3::pathText(output) + " is inside a game install (" +
             ue3::pathText(dir) + "), and melevel never writes to one";
    }
    if (dir == dir.parent_path()) {
      break;
    }
  }
  return std::nullopt;
}

} // namespace melevel::cli
