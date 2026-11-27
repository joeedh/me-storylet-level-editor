#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * The input of the conversation writer: the `conversation-spec.json` that the study's
 * `storylet compile` writes (version 1), as `me-gamedata-export`'s `add-conversation`
 * reads it, or one conversation of a `conversation-graph.json` (version 2,
 * `conversation_graph.h`), which adds checks, several starts and silent nodes. Paths are
 * under the game's BioGame folder.
 */
namespace melevel::app {

/** The check the game makes before a node plays: a plot bool's value, or a conditional. */
struct NodeCheck {
  enum class Kind : uint8_t { Bool, Conditional };
  Kind kind = Kind::Bool;
  int32_t id = 0;
  /** For a bool: the value it must have. */
  bool value = true;
  bool operator==(const NodeCheck &) const = default;
};

struct ReplyLink {
  /** The reply's index in `ConversationSpec::replies`. */
  int32_t reply = 0;
  int32_t paraphrase = 0;
  std::string category;
};

struct EntrySpec {
  int32_t id = 0;
  /** The line's string id; for a silent entry, the conversation's `silent` id. */
  int32_t text = 0;
  /** No line: no Kismet, and nothing it sets or runs. */
  bool silent = false;
  std::optional<NodeCheck> check;
  std::vector<ReplyLink> replies;
  float seconds = 0;
  std::optional<int32_t> sets;
  /** Unskippable unless given: the game leaves an unvoiced skippable line up until the
   *  player skips it. */
  bool skippable = false;
  std::optional<int32_t> transition;
};

struct ReplySpec {
  int32_t id = 0;
  /** As an entry's: the `silent` id for a silent (auto-continue) reply. */
  int32_t text = 0;
  bool silent = false;
  std::optional<NodeCheck> check;
  /** The entries' indices in `ConversationSpec::entries`. */
  std::vector<int32_t> entries;
  float seconds = 0;
  std::optional<int32_t> sets;
  /** REPLY_STANDARD or REPLY_AUTOCONTINUE. */
  std::string type = "REPLY_STANDARD";
  std::optional<int32_t> transition;
};

/** Bools set from the start's outputs, to tell its outcomes apart in a log. */
struct Diagnostics {
  std::optional<int32_t> out, failed, preloadDone;
};

/** FaceFX sets by instanced path; the template conversation's if not given. */
struct FaceSets {
  std::vector<std::string> male, female;
  std::string nonSpeaker;
};

struct ConversationSpec {
  std::string level;
  std::string templatePackage;
  std::string templateConversation;
  std::string package;
  std::string name;
  int32_t resRefId = 0;
  std::string sequence;
  /** The check spliced onto, with its output; or `beforeStart`. */
  std::optional<int32_t> after;
  std::optional<std::string> afterOutput;
  bool beforeStart = false;
  std::string startLike;
  /** "copy" or "owner". */
  std::string stage = "copy";
  int32_t conditional = 0;
  int32_t played = 0;
  /** The entries the conversation may start on, tried in order. */
  std::vector<int32_t> starts = {0};
  /** A string id no TLK holds, for silent nodes and no-wheel paraphrases. */
  std::optional<int32_t> silent;
  std::vector<EntrySpec> entries;
  std::vector<ReplySpec> replies;
  std::optional<Diagnostics> diagnostics;
  std::optional<FaceSets> faceSets;
};

/**
 * Reads a spec and checks it as the builder does: at least one entry, distinct node ids,
 * links to nodes that exist, known reply types and stages, either `after` with
 * `afterOutput` or `beforeStart`, and positive transitions. An unknown key is an error, so
 * that a newer spec isn't half read.
 */
ue3::Result<ConversationSpec> readConversationSpec(std::string_view json);

/**
 * The rules both readers apply, version 1's and the graph's own:
 *  - starts: at least one, each an entry, ascending, the last unchecked (the start sets
 *    `played` first, so if every start's check failed nothing would play);
 *  - checks: ids not negative;
 *  - silent nodes: entries and auto-continue replies only, with the `silent` id given and
 *    positive, no bool, transition or length, and entries skippable, as vanilla's are; at
 *    least one node that isn't silent, and no spoken node's text equal to `silent`.
 */
ue3::Status checkConversationSpec(const ConversationSpec &spec);

} // namespace melevel::app
