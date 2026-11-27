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
 *  - `nonTextLine` (entries): the entry's `bNonTextLine`;
 *  - `subtitle` (entries): a string id, shown by a `BioEvtSysTrackSubtitles` track in the
 *    node's InterpGroup for the line's length;
 *  - `voTrack` (entries): false leaves out the node's VO-elements track;
 *  - `completedSets` (entries and replies): a plot bool set when the node's Interp
 *    completes.
 */
namespace melevel::app {

struct NodeProbe {
  bool nonTextLine = false;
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

} // namespace melevel::app
