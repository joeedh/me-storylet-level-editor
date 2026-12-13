#pragma once

#include "app/conversation_graph.h"

#include "ue3/result.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

/**
 * A probe: settings for single nodes that the conversation graph doesn't have, for trying
 * out in game what the game does with them. They stay out of the graph, which is the
 * study's schema, until one is proven (`docs/plans/2026-11-26-skippable-lines.md`).
 *
 * The file is `{"version": 2, "conversations": {"<package>.<name>": {...}}}`, keyed by
 * conversation because node ids repeat across conversations. A conversation's probe has
 * `nodes`, by node id; `faceSetsFrom`, which gives a speaker another tag's face sets (for
 * a tag no face set is named after); `externalText`, string ids its nodes may show that
 * the graph has no string for, because another TLK holds them (vanilla's "Male"/"Female",
 * 134217731, as a gender control); and `locations`, a voice speaker's `[x, y, z]` in place
 * of where the level pass would put it. A node's settings:
 *
 *  - `nonTextLine` (entries): the entry's `bNonTextLine`, in place of the writer's rule
 *    (`entryNonTextLine`);
 *  - `subtitle` (entries): a string id, shown by a `BioEvtSysTrackSubtitles` track in the
 *    node's InterpGroup for the line's length;
 *  - `voTrack` (entries): false leaves out the node's VO-elements track;
 *  - `completedSets` (entries and replies): a plot bool set when the node's Interp
 *    completes;
 *  - `switchCamera` (entries and replies): a stage camera's name, keyed at 0 on a
 *    `BioEvtSysTrackSwitchCamera` track in the node's "Conversation" group;
 *  - `audio` (entries and replies): the line's spoken audio, a WAV of 16-bit mono PCM or
 *    a WEM, relative to the probe file (`app/voice_audio.h`): one file for both genders of
 *    Shepard, or `{"male": <file>, "female": <file>}`. A vanilla line's audio is reused by
 *    cutting its WEM from the game's AFC: importing vanilla's events left the line silent
 *    in game (`docs/debugging.md`).
 *
 * A conversation's `reverseSoundObjects`, for a test only, writes its sound objects in
 * reverse (`docs/plans/2026-12-13-shepard-audio.md`).
 */
namespace melevel::app {

/** A line's recordings: one for both genders, or a female one too. */
struct AudioFiles {
  std::string male;
  std::optional<std::string> female;
};

struct NodeProbe {
  std::optional<bool> nonTextLine;
  std::optional<int32_t> subtitle;
  bool voTrack = true;
  std::optional<int32_t> completedSets;
  std::optional<std::string> switchCamera;
  std::optional<AudioFiles> audio;

  /** The settings that differ from a plain build, as `key=value`, for reports. */
  std::vector<std::string> describe() const;
};

struct ConversationProbe {
  /** Probed nodes, by node id. */
  std::map<int32_t, NodeProbe> nodes;
  /** Speakers' tags, each with the tag whose face sets it takes. */
  std::map<std::string, std::string> faceSetsFrom;
  /** String ids from another TLK, which the graph needn't hold. */
  std::set<int32_t> externalText;
  /** Voice speakers' locations, by tag. */
  std::map<std::string, std::array<float, 3>> locations;
  /** The sound objects in reverse order, to tell lookup by position from by name. */
  bool reverseSoundObjects = false;
};

/** The tag whose face sets speaker `tag` takes: its own unless the probe says. */
std::string faceSetTag(const ConversationProbe *probe, const std::string &tag);

/** Each probed conversation, by `<package>.<name>`. */
using Probe = std::map<std::string, ConversationProbe>;

/** Every conversation's `externalText`, for the graph reader. */
std::set<int32_t> externalText(const Probe &probe);

/** Reads a probe file. Unknown keys are refused. */
ue3::Result<Probe> readProbe(std::string_view json);

/**
 * Refuses a probe that doesn't fit `levels`: a conversation, node or speaker not in them, a
 * silent node (it has no Kismet), an id that is both an entry and a reply, and an entry's
 * setting on a reply.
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
