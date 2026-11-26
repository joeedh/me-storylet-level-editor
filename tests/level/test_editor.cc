#include "level/editor.h"

#include "ue3/offsets.h"
#include "ue3/package.h"

#include "coredcc/base/runtime.h"

#include "hand_made_package.h"
#include "test_util.h"

#include <vector>

test_init;

using namespace ue3;
using melevel::level::PackageEditor;

/** The package as written, with no stored offsets. */
static std::vector<uint8_t> written(const Package &p)
{
  StoredOffsets none;
  none.exports.resize(p.exports.size());
  auto out = p.writeUncompressed(&none);
  test_assert(out.ok());
  return out.ok() ? std::move(out).value() : std::vector<uint8_t>();
}

/** Everything coredcc allocates is freed before test_end checks for leaks. */
static void run()
{
  auto read = Package::read(test_package::handMadePackage(0, 0), nullptr);
  test_assert(read.ok());
  Package p = std::move(read).value();
  const std::vector<uint8_t> original = written(p);

  coredcc::Runtime rt;
  std::vector<uint8_t> edited;
  {
    PackageEditor editor(rt, p);
    test_assert(editor.status().ok());

    // One edit of each kind.
    test_assert(editor.addName(test_package::wide("Added")).ok());
    ImportEntry im;
    im.classPackage = {0, 0};
    im.className = {1, 0};
    im.name = {2, 0};
    test_assert(editor.addImport(im).ok());
    ExportEntry e;
    e.classIndex = -2;
    e.name = {2, 0};
    test_assert(editor.addExport(e, {9, 8, 7}).ok());
    test_assert(editor.replaceExportData(0, {5, 5}).ok());
    test_assert(editor.steps() == 4);
    test_assert(editor.memoryUsed() > 0);

    test_assert(p.names.size() == 3 && p.imports.size() == 2 && p.exports.size() == 2);
    test_assert(p.exportData(0).size() == 2 && p.exports[0].dataSize == 2);
    test_assert(p.exportData(1).size() == 3 && p.exportData(1)[0] == 9);
    edited = written(p);
    auto back = Package::read(edited, nullptr);
    test_assert(back.ok() && back.value().exportData(1)[2] == 7);

    // Refused edits change nothing and aren't recorded.
    ExportEntry bad;
    bad.outer = 99;
    test_assert(!editor.addExport(bad, {}).ok());
    ImportEntry badImport;
    badImport.name = {50, 0};
    test_assert(!editor.addImport(badImport).ok());
    test_assert(!editor.replaceExportData(7, {}).ok());
    test_assert(editor.steps() == 4 && p.exports.size() == 2);

    // Undoing everything gives back the original bytes; redoing it, the edited ones.
    for (int i = 0; i < 4; i++) {
      test_assert(editor.undo().ok());
    }
    test_assert(!editor.canUndo());
    test_assert(written(p) == original);
    test_assert(!p.dataEdited(0));
    for (int i = 0; i < 4; i++) {
      test_assert(editor.redo().ok());
    }
    test_assert(!editor.canRedo());
    test_assert(written(p) == edited);

    // Replacing data twice undoes to the first replacement, then to the image.
    test_assert(editor.replaceExportData(0, {1}).ok());
    test_assert(p.exportData(0).size() == 1);
    test_assert(editor.undo().ok());
    test_assert(written(p) == edited);
    for (int i = 0; i < 4; i++) {
      test_assert(editor.undo().ok());
    }
    test_assert(written(p) == original);
  }

  // A second editor on the same runtime reuses the registered commands.
  {
    PackageEditor again(rt, p);
    test_assert(again.status().ok());
    test_assert(again.addName(test_package::wide("Again")).ok());
    test_assert(again.undo().ok());
    test_assert(written(p) == original);
  }
}

int main()
{
  run();
  return test_end();
}
