// melevel resave-tlk: reads a talk file (ue3/tlk.h), writes it back with melevel's own
// tree, reads that back, and checks that every entry, male and female, and the minimum
// version came through unchanged. The bytes differ: vanilla shares strings and LEC's tree
// depends on .NET's sort, so only the content can match.

#include "cli/commands.h"
#include "cli/load.h"

#include "ue3/file.h"
#include "ue3/sha256.h"
#include "ue3/tlk.h"

#include "coredcc/base/json_writer.h"

#include <filesystem>

namespace melevel::cli {

int resaveTlk(const Args &args)
{
  if (args.positional.size() != 2) {
    return printError("usage: melevel resave-tlk <in.tlk> <out.tlk> [--out <file>]");
  }
  std::filesystem::path in = argPath(args.positional[0]), out = argPath(args.positional[1]);
  if (std::optional<std::string> why = refuseOutput(out, in)) {
    return printError(*why);
  }
  auto bytes = ue3::readFile(in);
  if (!bytes.ok()) {
    return printError(bytes.error().message());
  }
  auto file = ue3::readTlk(bytes.value());
  if (!file.ok()) {
    return printError(ue3::Error(file.error().message()).within(args.positional[0]).message());
  }
  auto written = ue3::writeTlk(file.value());
  if (!written.ok()) {
    return printError(written.error().message());
  }
  auto back = ue3::readTlk(written.value());
  bool same = back.ok() && back.value() == file.value();
  std::error_code ec;
  std::filesystem::create_directories(out.parent_path(), ec);
  if (ue3::Status st = ue3::writeFile(out, written.value()); !st.ok()) {
    return printError(st.error().message());
  }

  auto count = [](const std::vector<ue3::TlkEntry> &entries, bool placeholders) {
    int64_t n = 0;
    for (const ue3::TlkEntry &e : entries) {
      n += (!e.text) == placeholders;
    }
    return n;
  };
  const ue3::TlkFile &f = file.value();
  coredcc::JsonWriter w;
  w.beginObject();
  w.key("tool").string(toolVersion());
  w.key("source").beginObject();
  w.key("path").string(ue3::pathText(in));
  w.key("size").integer(int64_t(bytes.value().size()));
  w.key("sha256").string(ue3::hexBytes(ue3::sha256(bytes.value())));
  w.endObject();
  w.key("output").beginObject();
  w.key("path").string(ue3::pathText(out));
  w.key("size").integer(int64_t(written.value().size()));
  w.key("sha256").string(ue3::hexBytes(ue3::sha256(written.value())));
  w.endObject();
  w.key("minVersion").integer(int64_t(f.minVersion));
  w.key("male").integer(count(f.male, false));
  w.key("placeholders").integer(count(f.male, true));
  w.key("female").integer(count(f.female, false));
  w.key("readBackSame").boolean(same);
  w.endObject();
  int code = printResult(args, w.take());
  return same ? code : 1;
}

} // namespace melevel::cli
