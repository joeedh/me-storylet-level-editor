// Edits to a package's tables and export data, each with its exact inverse. See the
// "Edits" section of `Package`.

#include "ue3/package.h"

#include <cstdlib>

namespace ue3 {

int32_t Package::addName(FString name)
{
  names.push_back(std::move(name));
  return int32_t(names.size() - 1);
}

void Package::removeLastName()
{
  if (names.empty()) {
    std::abort();
  }
  names.pop_back();
}

ObjectIndex Package::addImport(ImportEntry entry)
{
  entry.tableAt = 0;
  imports.push_back(std::move(entry));
  return -ObjectIndex(imports.size());
}

void Package::removeLastImport()
{
  if (imports.empty()) {
    std::abort();
  }
  imports.pop_back();
}

ObjectIndex Package::addExport(ExportEntry entry, std::vector<uint8_t> data)
{
  entry.dataSize = int32_t(data.size());
  entry.dataOffset = 0;
  entry.tableAt = 0;
  exports.push_back(std::move(entry));
  layout.dependencies.resize(exports.size());
  editedData_[exports.size() - 1] = std::move(data);
  return ObjectIndex(exports.size());
}

void Package::removeLastExport()
{
  if (exports.empty()) {
    std::abort();
  }
  editedData_.erase(exports.size() - 1);
  exports.pop_back();
  layout.dependencies.resize(exports.size());
}

Package::DataState Package::replaceExportData(size_t i, std::vector<uint8_t> data)
{
  DataState old;
  old.dataSize = exports.at(i).dataSize;
  auto it = editedData_.find(i);
  if (it != editedData_.end()) {
    old.edited = std::move(it->second);
  }
  exports[i].dataSize = int32_t(data.size());
  editedData_[i] = std::move(data);
  return old;
}

void Package::restoreExportData(size_t i, DataState state)
{
  exports.at(i).dataSize = state.dataSize;
  if (state.edited) {
    editedData_[i] = std::move(*state.edited);
  }
  else {
    editedData_.erase(i);
  }
}

} // namespace ue3
