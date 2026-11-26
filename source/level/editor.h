#pragma once

#include "ue3/package.h"
#include "ue3/package_diff.h"

#include "coredcc/api/context.h"
#include "coredcc/base/status.h"
#include "coredcc/command/executor.h"

#include <cstdint>
#include <vector>

/**
 * Undoable edits to a package, as coredcc commands.
 *
 * Each edit is one command in a linear history, holding only what it changed: an added
 * entry is removed on undo, and replaced data keeps the bytes it replaced. Undoing every
 * command gives back the package exactly as it was.
 *
 * Commands reach the package through a pointer they hold, so the package isn't a coredcc
 * block: coredcc needs no Library for commands (`Context` takes none), and these run with
 * `CommandExecutor::runInstance`. The history's memory budget is unlimited, since a
 * dropped step would break "undo gives back the original".
 */
namespace melevel::level {

class PackageEditor {
public:
  /**
   * Edits `package`, which must outlive this. `rt` holds the command registry; the edit
   * commands are registered in it on first use.
   */
  PackageEditor(coredcc::Runtime &rt, ue3::Package &package);
  ~PackageEditor();
  PackageEditor(const PackageEditor &) = delete;
  PackageEditor &operator=(const PackageEditor &) = delete;

  /** Whether the commands could be registered. Every edit fails if not. */
  coredcc::Status status() const { return status_; }

  /** Appends a name. */
  coredcc::Status addName(ue3::FString name);
  /** Appends an import. Its names and outer must be in the package. */
  coredcc::Status addImport(ue3::ImportEntry entry);
  /**
   * Appends an export holding `data`. Its name, class, super, outer and archetype must be
   * in the package; its outer may not be itself.
   */
  coredcc::Status addExport(ue3::ExportEntry entry, std::vector<uint8_t> data);
  /** Replaces export `index`'s data (0-based). */
  coredcc::Status replaceExportData(size_t index, std::vector<uint8_t> data);

  /**
   * Runs every edit in `edits`, one command each: the names, imports and exports in order,
   * then the data replacements. Stops at the first that fails, saying which; the ones
   * before it stay done, and can be undone.
   */
  coredcc::Status apply(ue3::PackageEdits edits);

  coredcc::Status undo();
  coredcc::Status redo();
  bool canUndo() const { return history_.canUndo(); }
  bool canRedo() const { return history_.canRedo(); }
  /** Commands in the history, undone ones included. */
  int steps() const { return history_.size(); }
  /** Bytes the history holds for undo. */
  uint64_t memoryUsed() const { return history_.memoryUsed(); }

private:
  ue3::Package &package_;
  coredcc::LinearHistory history_;
  coredcc::CommandExecutor executor_;
  coredcc::Context ctx_;
  coredcc::Status status_;
};

} // namespace melevel::level
