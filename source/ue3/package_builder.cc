#include "ue3/package_builder.h"

#include "ue3/writer.h"

#include <algorithm>

namespace ue3 {

namespace {

std::string lower(std::string_view s)
{
  std::string out(s);
  for (char &c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = char(c - 'A' + 'a');
    }
  }
  return out;
}


} // namespace

std::pair<std::string_view, int32_t> splitNumber(std::string_view text)
{
  size_t us = text.rfind('_');
  if (us == std::string_view::npos || us + 1 >= text.size() || text.size() - us > 10) {
    return {text, 0};
  }
  std::string_view digits = text.substr(us + 1);
  if (!std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; }) ||
      (digits[0] == '0' && digits.size() > 1)) {
    return {text, 0};
  }
  int64_t n = 0;
  for (char c : digits) {
    n = n * 10 + (c - '0');
  }
  if (n >= INT32_MAX) {
    return {text, 0};
  }
  return {text.substr(0, us), int32_t(n + 1)};
}

PackageBuilder::PackageBuilder(const Package &host)
    : host_(host), work_(host), names_(host.names)
{
  for (size_t i = 0; i < work_.exports.size(); i++) {
    exportPaths_.emplace(lower(work_.objectPath(ObjectIndex(i + 1))), ObjectIndex(i + 1));
  }
  for (size_t i = 0; i < work_.imports.size(); i++) {
    importPaths_.emplace(lower(work_.objectPath(-ObjectIndex(i + 1))), -ObjectIndex(i + 1));
  }
}

NameRef PackageBuilder::nameRef(std::string_view text)
{
  auto [base, number] = splitNumber(text);
  if (number != 0) {
    // The base exactly: the engine splits only the last number off, so "cam2_1_0" is
    // "cam2_1" with number 1, never "cam2" because the table holds "cam2".
    if (std::optional<int32_t> found = names_.exact(base)) {
      return NameRef{*found, number};
    }
    // As the engine does, a numbered name's base is what the table holds.
    int32_t index = work_.addName(FString{std::string(base), true});
    names_.add(base, index);
    return NameRef{index, number};
  }
  if (auto found = names_.find(text)) {
    return *found;
  }
  int32_t index = work_.addName(FString{std::string(text), true});
  names_.add(text, index);
  return NameRef{index, 0};
}

NameRef PackageBuilder::exactName(std::string_view text, int32_t number)
{
  if (auto found = names_.exact(text)) {
    return NameRef{*found, number};
  }
  int32_t index = work_.addName(FString{std::string(text), true});
  names_.add(text, index);
  return NameRef{index, number};
}

ObjectIndex PackageBuilder::findExport(std::string_view path) const
{
  auto it = exportPaths_.find(lower(path));
  return it == exportPaths_.end() ? 0 : it->second;
}

ObjectIndex PackageBuilder::findImport(std::string_view path) const
{
  auto it = importPaths_.find(lower(path));
  return it == importPaths_.end() ? 0 : it->second;
}

ObjectIndex PackageBuilder::addImport(const ImportEntry &entry)
{
  ObjectIndex index = work_.addImport(entry);
  importPaths_.emplace(lower(work_.objectPath(index)), index);
  return index;
}

ObjectIndex PackageBuilder::addExport(const ExportEntry &entry, std::vector<Property> props,
                                      ExportPrefix prefix)
{
  ObjectIndex index = work_.addExport(entry, {});
  exportPaths_.emplace(lower(work_.objectPath(index)), index);
  Edited &e = edited_[size_t(index) - 1];
  e.props = std::move(props);
  e.prefix = prefix;
  return index;
}

Status PackageBuilder::editBinary(ObjectIndex index, BinaryEdit edit)
{
  if (index <= 0 || size_t(index) > host_.exports.size()) {
    return Error("export " + std::to_string(index) + " isn't the host's, so its binary "
                 "can't be edited");
  }
  binaryEdits_[size_t(index) - 1].push_back(std::move(edit));
  return Status();
}

Status PackageBuilder::setBinary(ObjectIndex index, std::vector<uint8_t> binary)
{
  if (index <= 0 || size_t(index) <= host_.exports.size() ||
      size_t(index) > work_.exports.size()) {
    return Error("export " + std::to_string(index) + " isn't a new one, so its binary "
                 "can't be set");
  }
  edited_.at(size_t(index) - 1).binary = std::move(binary);
  return Status();
}

Result<std::vector<Property> *> PackageBuilder::properties(ObjectIndex index, Schemas &schemas)
{
  if (index <= 0 || size_t(index) > work_.exports.size()) {
    return Error("no export " + std::to_string(index));
  }
  size_t i = size_t(index) - 1;
  auto it = edited_.find(i);
  if (it != edited_.end()) {
    return &it->second.props;
  }
  UE3_TRY_ASSIGN(ExportProperties read, readExportProperties(host_, i, schemas));
  Edited &e = edited_[i];
  e.props = read.props;
  e.read = std::make_unique<ExportProperties>(std::move(read));
  return &e.props;
}

Result<PackageEdits> PackageBuilder::finish(Schemas &schemas)
{
  // Writing a list can add names (tag types, struct names), so the table is final only
  // after every list is written.
  std::map<size_t, std::vector<uint8_t>> data;
  for (auto &[i, edits] : binaryEdits_) {
    std::string label = work_.objectPath(ObjectIndex(i + 1));
    if (edited_.count(i)) {
      return Error("both its properties and its binary are edited").within(label);
    }
    auto read = readExportProperties(host_, i, schemas);
    if (!read.ok()) {
      return std::move(read).takeError().within(label);
    }
    auto old = host_.exportData(i);
    size_t end = read.value().end;
    std::vector<uint8_t> binary(old.begin() + std::ptrdiff_t(end), old.end());
    for (BinaryEdit &edit : edits) {
      if (Status st = edit(binary); !st.ok()) {
        return Error(st.error().message()).within(label);
      }
    }
    std::vector<uint8_t> out(old.begin(), old.begin() + std::ptrdiff_t(end));
    out.insert(out.end(), binary.begin(), binary.end());
    data[i] = std::move(out);
  }
  for (auto &[i, e] : edited_) {
    std::string label = work_.objectPath(ObjectIndex(i + 1));
    if (e.read) {
      auto out = writeExportProperties(host_, i, schemas, *this, *e.read, e.props);
      if (!out.ok()) {
        return std::move(out).takeError().within(label);
      }
      data[i] = std::move(out).value();
      continue;
    }
    auto def = schemas.classOfExport(work_, i);
    if (!def.ok()) {
      return std::move(def).takeError().within(label);
    }
    bool isDefault = (work_.exports[i].objectFlags & ObjectFlags::ClassDefaultObject) != 0;
    auto list = writeTaggedList(*this, *def.value(), e.props, isDefault);
    if (!list.ok()) {
      return std::move(list).takeError().within(label);
    }
    ByteWriter w;
    if (e.prefix.stateFrame) {
      const ExportEntry &entry = work_.exports[i];
      if (!(entry.objectFlags & ObjectFlags::HasStack)) {
        return Error("a state frame without the HasStack flag").within(label);
      }
      w.i32(entry.classIndex); // Node
      w.i32(entry.classIndex); // StateNode
      w.u64(~uint64_t(0));     // ProbeMask
      w.u16(0);                // LatentAction
      w.i32(0);                // state stack count
      w.i32(-1);               // Offset
    }
    w.i32(e.prefix.netIndex);
    w.bytes(list.value());
    w.bytes(e.binary);
    data[i] = std::move(w).take();
  }

  PackageEdits edits;
  edits.names.assign(work_.names.begin() + std::ptrdiff_t(host_.names.size()),
                     work_.names.end());
  edits.imports.assign(work_.imports.begin() + std::ptrdiff_t(host_.imports.size()),
                       work_.imports.end());
  for (size_t i = host_.exports.size(); i < work_.exports.size(); i++) {
    PackageEdits::AddedExport added;
    added.entry = work_.exports[i];
    added.data = std::move(data[i]);
    edits.exports.push_back(std::move(added));
  }
  for (auto &[i, bytes] : data) {
    if (i >= host_.exports.size()) {
      continue;
    }
    // A host export that was only read comes back as it was.
    auto old = host_.exportData(i);
    if (!std::equal(old.begin(), old.end(), bytes.begin(), bytes.end())) {
      edits.replaced.push_back({i, std::move(bytes)});
    }
  }
  return edits;
}

} // namespace ue3
