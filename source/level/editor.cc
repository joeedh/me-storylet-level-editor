// The package edit commands, and PackageEditor, which runs them. See editor.h.

#include "level/editor.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/command/command.h"

#include <string>
#include <utility>

namespace melevel::level {

namespace {

using coredcc::Context;
using coredcc::Status;
using coredcc::StatusCode;
using ue3::ObjectIndex;
using ue3::Package;
namespace lbt = litestl::binding::types;

Status invalid(const std::string &why)
{
  return Status::error(StatusCode::InvalidArgument, why.c_str());
}

bool nameInRange(const Package &p, ue3::NameRef n)
{
  return n.index >= 0 && size_t(n.index) < p.names.size() && n.number >= 0;
}

/** 0, or an import or export of the package. */
bool objectInRange(const Package &p, ObjectIndex i)
{
  return i == 0 || (i > 0 && size_t(i) <= p.exports.size()) ||
         (i < 0 && size_t(-int64_t(i)) <= p.imports.size());
}

// The commands' parameters are set by PackageEditor before it runs them. Each binds its
// slots for coredcc's interface registry (defineBindings).

struct AddName {
  Package *package = nullptr;
  ue3::FString name;

  Status canRun(Context &) const { return Status(); }
  Status exec(Context &)
  {
    package->addName(name);
    return Status();
  }
  void undo(Context &) { package->removeLastName(); }
  uint64_t memSize() const { return sizeof(*this) + name.text.capacity(); }
  void discard() {}

  static lbt::Struct<AddName> *defineBindings()
  {
    auto *st = new lbt::Struct<AddName>("melevel::level::AddName", sizeof(AddName));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, memSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

struct AddImport {
  Package *package = nullptr;
  ue3::ImportEntry entry;

  Status canRun(Context &) const
  {
    if (!nameInRange(*package, entry.classPackage) || !nameInRange(*package, entry.className) ||
        !nameInRange(*package, entry.name)) {
      return invalid("the import names a name the package doesn't have");
    }
    if (!objectInRange(*package, entry.outer)) {
      return invalid("the import's outer isn't in the package");
    }
    return Status();
  }
  Status exec(Context &)
  {
    package->addImport(entry);
    return Status();
  }
  void undo(Context &) { package->removeLastImport(); }
  uint64_t memSize() const { return sizeof(*this); }
  void discard() {}

  static lbt::Struct<AddImport> *defineBindings()
  {
    auto *st = new lbt::Struct<AddImport>("melevel::level::AddImport", sizeof(AddImport));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, memSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/** Keeps its data, so that redo (exec again) can add it again. */
struct AddExport {
  Package *package = nullptr;
  ue3::ExportEntry entry;
  std::vector<uint8_t> data;

  Status canRun(Context &) const
  {
    const Package &p = *package;
    if (!nameInRange(p, entry.name)) {
      return invalid("the export names a name the package doesn't have");
    }
    for (ObjectIndex i : {entry.classIndex, entry.superIndex, entry.outer, entry.archetype}) {
      if (!objectInRange(p, i)) {
        return invalid("the export refers to object " + std::to_string(i) +
                       ", which isn't in the package");
      }
    }
    return Status();
  }
  Status exec(Context &)
  {
    package->addExport(entry, data);
    return Status();
  }
  void undo(Context &) { package->removeLastExport(); }
  uint64_t memSize() const { return sizeof(*this) + data.capacity(); }
  void discard() {}

  static lbt::Struct<AddExport> *defineBindings()
  {
    auto *st = new lbt::Struct<AddExport>("melevel::level::AddExport", sizeof(AddExport));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, memSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/** Keeps the new data for redo, and the old for undo. */
struct ReplaceExportData {
  Package *package = nullptr;
  size_t index = 0;
  std::vector<uint8_t> data;
  Package::DataState old;

  Status canRun(Context &) const
  {
    if (index >= package->exports.size()) {
      return invalid("export " + std::to_string(index + 1) + " isn't in the package");
    }
    return Status();
  }
  Status exec(Context &)
  {
    old = package->replaceExportData(index, data);
    return Status();
  }
  void undo(Context &)
  {
    package->restoreExportData(index, std::move(old));
    old = {};
  }
  uint64_t memSize() const
  {
    return sizeof(*this) + data.capacity() + (old.edited ? old.edited->capacity() : 0);
  }
  void discard() {}

  static lbt::Struct<ReplaceExportData> *defineBindings()
  {
    auto *st = new lbt::Struct<ReplaceExportData>("melevel::level::ReplaceExportData",
                                                  sizeof(ReplaceExportData));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, memSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

constexpr const char *kAddName = "ue3.package.addName";
constexpr const char *kAddImport = "ue3.package.addImport";
constexpr const char *kAddExport = "ue3.package.addExport";
constexpr const char *kReplaceExportData = "ue3.package.replaceExportData";

template <class Impl> Status registerCommand(coredcc::Runtime &rt, const char *id)
{
  if (rt.ext<coredcc::CommandRegistry>().find(id)) {
    return Status();
  }
  auto def = coredcc::addNativeCommand<Impl>(rt, coredcc::CommandDef(id).flags(
                                                     coredcc::CommandFlags::Private));
  return def.ok() ? Status() : def.status();
}

/** Runs `impl` (made with litestl::alloc::New) as the command `id`. */
template <class Impl>
Status run(coredcc::CommandExecutor &ex, Context &ctx, const char *id, Impl *impl)
{
  coredcc::Runtime &rt = ctx.runtime();
  const coredcc::CommandDef *def = rt.ext<coredcc::CommandRegistry>().find(id);
  if (!def) {
    litestl::alloc::Delete(impl);
    return Status::error(StatusCode::FailedPrecondition, "the edit commands aren't registered");
  }
  auto cmd = coredcc::own<coredcc::Command>(rt, std::string(id) + "#impl", impl);
  if (!cmd.ok()) {
    return cmd.status();
  }
  auto out = ex.runInstance(ctx, *def, std::move(cmd).value(), def->newInputs());
  return out.ok() ? Status() : out.status();
}

} // namespace

PackageEditor::PackageEditor(coredcc::Runtime &rt, ue3::Package &package)
    : package_(package), executor_(&rt, &history_),
      ctx_(&rt, nullptr, coredcc::PointerRef())
{
  history_.setMemoryBudget(UINT64_MAX);
  for (Status s : {registerCommand<AddName>(rt, kAddName),
                   registerCommand<AddImport>(rt, kAddImport),
                   registerCommand<AddExport>(rt, kAddExport),
                   registerCommand<ReplaceExportData>(rt, kReplaceExportData)}) {
    if (!s.ok() && status_.ok()) {
      status_ = s;
    }
  }
}

PackageEditor::~PackageEditor()
{
  // The commands point at the package: the history goes first.
  history_.clear();
}

Status PackageEditor::addName(ue3::FString name)
{
  if (!status_.ok()) {
    return status_;
  }
  auto *c = litestl::alloc::New<AddName>("melevel::level::AddName");
  c->package = &package_;
  c->name = std::move(name);
  return run(executor_, ctx_, kAddName, c);
}

Status PackageEditor::addImport(ue3::ImportEntry entry)
{
  if (!status_.ok()) {
    return status_;
  }
  auto *c = litestl::alloc::New<AddImport>("melevel::level::AddImport");
  c->package = &package_;
  c->entry = std::move(entry);
  return run(executor_, ctx_, kAddImport, c);
}

Status PackageEditor::addExport(ue3::ExportEntry entry, std::vector<uint8_t> data)
{
  if (!status_.ok()) {
    return status_;
  }
  auto *c = litestl::alloc::New<AddExport>("melevel::level::AddExport");
  c->package = &package_;
  c->entry = std::move(entry);
  c->data = std::move(data);
  return run(executor_, ctx_, kAddExport, c);
}

Status PackageEditor::replaceExportData(size_t index, std::vector<uint8_t> data)
{
  if (!status_.ok()) {
    return status_;
  }
  auto *c = litestl::alloc::New<ReplaceExportData>("melevel::level::ReplaceExportData");
  c->package = &package_;
  c->index = index;
  c->data = std::move(data);
  return run(executor_, ctx_, kReplaceExportData, c);
}

Status PackageEditor::apply(ue3::PackageEdits edits)
{
  auto failed = [](const Status &s, const std::string &what) {
    return Status::error(s.code(), (what + ": " + s.message()).c_str());
  };
  for (ue3::FString &n : edits.names) {
    std::string text = n.text;
    if (Status s = addName(std::move(n)); !s.ok()) {
      return failed(s, "adding the name " + text);
    }
  }
  for (ue3::ImportEntry &im : edits.imports) {
    if (Status s = addImport(im); !s.ok()) {
      return failed(s, "adding import " + std::to_string(package_.imports.size() + 1));
    }
  }
  for (ue3::PackageEdits::AddedExport &x : edits.exports) {
    if (Status s = addExport(x.entry, std::move(x.data)); !s.ok()) {
      return failed(s, "adding export " + std::to_string(package_.exports.size() + 1));
    }
  }
  for (ue3::PackageEdits::ReplacedData &r : edits.replaced) {
    if (Status s = replaceExportData(r.index, std::move(r.data)); !s.ok()) {
      return failed(s, "replacing export " + std::to_string(r.index + 1) + "'s data");
    }
  }
  return Status();
}

Status PackageEditor::undo() { return executor_.undo(ctx_); }

Status PackageEditor::redo() { return executor_.redo(ctx_); }

} // namespace melevel::level
