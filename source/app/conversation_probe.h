#pragma once

#include "app/conversation_graph.h"

#include "ue3/result.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * A probe: settings for single nodes that the conversation graph doesn't have, for trying
 * out in game what the game does with them. They stay out of the graph, which is the
 * study's schema, until one is proven (`docs/plans/2026-11-26-skippable-lines.md`).
 *
 * The file is `{"version": 1, "conversations": {"<package>.<name>": {"<node id>": {...}}}}`,
 * keyed by conversation because node ids repeat across conversations. A node's settings:
 *
 *  - `nonTextLine` (entries): the entry's `bNonTextLine`, in place of the writer's rule
 *    (`entryNonTextLine`);
 *  - `subtitle` (entries): a string id, shown by a `BioEvtSysTrackSubtitles` track in the
 *    node's InterpGroup for the line's length;
 *  - `voTrack` (entries): false leaves out the node's VO-elements track;
 *  - `completedSets` (entries and replies): a plot bool set when the node's Interp
 *    completes.
 */
namespace melevel::app {

struct NodeProbe {
  std::optional<bool> nonTextLine;
  std::optional<int32_t> subtitle;
  bool voTrack = true;
  std::optional<int32_t> completedSets;

  /** The settings that differ from a plain build, as `key=value`, for reports. */
  std::vector<std::string> describe() const;
};

/** A conversation's probed nodes, by node id. */
using ConversationProbe = std::map<int32_t, NodeProbe>;

/** Each probed conversation, by `<package>.<name>`. */
using Probe = std::map<std::string, ConversationProbe>;

/** Reads a probe file. Unknown keys are refused. */
ue3::Result<Probe> readProbe(std::string_view json);

/**
 * Refuses a probe that doesn't fit `levels`: a conversation or node not in them, a silent
 * node (it has no Kismet), an id that is both an entry and a reply, and an entry's setting
 * on a reply.
 */
ue3::Status checkProbe(const Probe &probe, const std::vector<GraphLevel> &levels);

/** The probe's settings for `node`, or the plain ones if it has none. */
const NodeProbe &probeOf(const ConversationProbe *probe, int32_t node);

/**
 * An entry's `bNonTextLine`: the probe's if it gives one, else true for a spoken entry the
 * player can skip. Our lines have no VO, and a skippable line with no VO waits until
 * skipped unless it is a non-text line; one still shows its text, ends after its length,
 * and can be skipped (the probe of 2026-11-26, `docs/plans/2026-11-26-skippable-lines.md`).
 */
bool entryNonTextLine(const EntrySpec &entry, const NodeProbe &probe);

} // namespace melevel::app
