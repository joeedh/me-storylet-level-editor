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

/** The games' speaker indices for Shepard and the owner; speakers are 0 and up. */
constexpr int32_t kPlayerSpeaker = -2;
constexpr int32_t kOwnerSpeaker = -1;

/** A speaker besides the owner and Shepard, found by the game by its actor's tag. */
struct SpeakerSpec {
  std::string tag;
  /**
   * "existing" (an actor in the level), "party" (a squadmate) or "voice" (no actor: the
   * level pass adds an invisible point of interest with the tag, `app/voice_speakers.h`).
   */
  std::string binding;
  /** A voice's name, the string id its subtitle shows; other speakers' actors have one. */
  std::optional<int32_t> name;
};

struct EntrySpec {
  int32_t id = 0;
  /** Speaker indices: the owner speaks to Shepard unless given. */
  int32_t speaker = kOwnerSpeaker;
  int32_t listener = kPlayerSpeaker;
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

/** A string the conversation's nodes show, for the mod's TLKs; the graph's only. */
struct StringSpec {
  int32_t id = 0;
  std::string text;
  /** The text for a female Shepard, when it differs. */
  std::optional<std::string> female;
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
  /**
   * What the start binds of `startLike`'s: "copy", all of its links; "owner", only
   * `Owner`. Binding `Stage` walks the player to a mark even with no node bound, so
   * there is no mode for the stage alone (`docs/plans/2026-11-30-voice-camera.md`).
   */
  std::string stage = "copy";
  int32_t conditional = 0;
  int32_t played = 0;
  /** The entries the conversation may start on, tried in order. */
  std::vector<int32_t> starts = {0};
  /** A string id no TLK holds, for silent nodes and no-wheel paraphrases. */
  std::optional<int32_t> silent;
  std::vector<SpeakerSpec> speakers;
  std::vector<StringSpec> strings;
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
 *    least one node that isn't silent, and no spoken node's text equal to `silent`;
 *  - speakers: bound `existing` or `party`, with tags non-empty and distinct ignoring case,
 *    and each speaking or listening on some entry; an entry spoken by the owner or a
 *    speaker, and heard by Shepard, the owner or a speaker. Vanilla does no other.
 */
ue3::Status checkConversationSpec(const ConversationSpec &spec);

/**
 * A start's `aSpeakerList`: the speakers of the entries reachable from entry `start`, in
 * preorder depth-first order of first visit (the entry, then each of its replies' entries
 * in turn), silent entries included and listeners not. Vanilla's rule, on 7,177 of 7,178
 * starts (`docs/plans/2026-11-26-speakers.md`); breadth-first order differs on 370.
 */
std::vector<int32_t> startSpeakers(const ConversationSpec &spec, int32_t start);

} // namespace melevel::app
