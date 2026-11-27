#pragma once

#include "ue3/compare.h"

#include "coredcc/base/json_writer.h"

#include <string>
#include <vector>

/** JSON pieces that several commands print. */
namespace melevel::cli {

/** `key: [...]`, a list of strings. */
inline void writeStrings(coredcc::JsonWriter &w, const char *key,
                         const std::vector<std::string> &list)
{
  w.key(key).beginArray();
  for (const std::string &s : list) {
    w.string(s);
  }
  w.endArray();
}

/** `key: [{key, what}]`, the exports two packages differ in. */
inline void writeDifferences(coredcc::JsonWriter &w, const char *key,
                             const std::vector<ue3::ExportDifference> &list)
{
  w.key(key).beginArray();
  for (const ue3::ExportDifference &d : list) {
    w.beginObject();
    w.key("key").string(d.key);
    writeStrings(w, "what", d.what);
    w.endObject();
  }
  w.endArray();
}

} // namespace melevel::cli
