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
 * reads it. Paths are under the game's BioGame folder.
 */
namespace melevel::app {

struct ReplyLink {
  /** The reply's index in `ConversationSpec::replies`. */
  int32_t reply = 0;
  int32_t paraphrase = 0;
  std::string category;
};

struct EntrySpec {
  int32_t id = 0;
  int32_t text = 0;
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
  int32_t text = 0;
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

} // namespace melevel::app
