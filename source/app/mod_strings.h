#pragma once

#include "app/conversation_graph.h"

#include "ue3/result.h"
#include "ue3/tlk.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * A mod's strings: the conversation graph's strings written into an LE3 DLC mod's talk
 * files, one per language, as `docs/plans/2026-11-29-tlk-writer.md` describes. The format
 * is `ue3/tlk.h`'s; this is what the game and the starter kit expect of a mod's files:
 *
 *  - `<DLC folder>_<LANG>.tlk` for each of `kTlkLanguages`, loose in `CookedPCConsole`,
 *    all holding the same ids. Every language gets the graph's English text until the
 *    study has translations;
 *  - the kit's own entries at the Mount's TLK id N: the internal name at N, the folder
 *    name at N + 1, the language code at N + 2, and "Male"/"Female" at N + 3. A graph id
 *    from N to N + 3 is refused.
 *
 * TLK edits aren't coredcc commands, so they have no undo or replay.
 */
namespace melevel::app {

inline constexpr std::array<std::string_view, 8> kTlkLanguages = {
    "INT", "DEU", "ESN", "FRA", "ITA", "JPN", "POL", "RUS"};

/** The kit's entries are this many ids from the Mount's TLK id on. */
inline constexpr int32_t kKitStrings = 4;

/** The TLK id an LE3 `Mount.dlc` names (at 0x1C, as LEC's `MountFile` reads it). */
ue3::Result<int32_t> mountTlkId(std::span<const uint8_t> mount);

struct ModStringsEdit {
  /** The edited files, in `kTlkLanguages` order. */
  std::vector<ue3::TlkFile> files;
  /** The graph's strings, each once, by id. */
  std::vector<StringSpec> strings;
  /** Every conversation's silent id. */
  std::vector<int32_t> silent;
  /** Graph ids the input already held, whose entries are replaced. */
  std::vector<int32_t> replaced;
};

/**
 * The graph's strings written into `files` (in `kTlkLanguages` order): each graph id is
 * removed from both sections, then given its male text and, if gendered, its female text,
 * in `tlkOrder`. Refuses, before editing anything:
 *  - languages whose files hold different ids, in either section;
 *  - a file holding any conversation's silent id, which would make a silent node show
 *    text (one left by an earlier `add-strings`, say);
 *  - a graph id among the kit's entries.
 */
ue3::Result<ModStringsEdit> editModStrings(const std::vector<GraphLevel> &graph,
                                           int32_t kitId, std::vector<ue3::TlkFile> files);

/**
 * The problems with `written` (the edited files' bytes, in `kTlkLanguages` order), read
 * back with `ue3::readTlk` and compared with `before`, the files as they were: every
 * graph string there, with its female text exactly when gendered; every other entry
 * unchanged and in order; the languages holding the same ids; and no silent id. Empty
 * when all is well.
 */
std::vector<std::string> checkModStrings(const ModStringsEdit &edit,
                                         const std::vector<ue3::TlkFile> &before,
                                         const std::vector<std::vector<uint8_t>> &written);

} // namespace melevel::app
