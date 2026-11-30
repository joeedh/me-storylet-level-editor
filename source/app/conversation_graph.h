#pragma once

#include "app/conversation_spec.h"

#include "ue3/result.h"

#include <set>
#include <string>
#include <string_view>
#include <vector>

/**
 * Reading `conversation-graph.json`, the study's conversation graph (schema version 3,
 * study `src/storylet/compile/convgraph.ts`): a change set's conversations, grouped by host
 * level, so that each level is built once. Version 3 gives every speaker a `name`, a
 * string id or null, which only a `voice` may have; version 2, with no `name`, still reads.
 *
 * The reader keeps the study's rules (unknown keys refused, every key needed, null for
 * none) and the writer's (`checkConversationSpec`). It refuses, for now, what the writer
 * can't build yet: LE2 and `REPLY_DIALOGEND`.
 */
namespace melevel::app {

struct GraphLevel {
  /** The host level's path under BioGame. */
  std::string level;
  /** In the file's order, which is the order they are built in. */
  std::vector<ConversationSpec> conversations;
};

/**
 * Reads the file. Each conversation keeps its strings, checked:
 *  - ids positive, below 2^27 (higher ids show as `$<id>` in game), and given once;
 *  - text a TLK can hold (`ue3::tlkText`), and a female text, if given, non-empty and
 *    different from the male one, as vanilla's always are;
 *  - every spoken node's text and every paraphrase but the silent id has a string, unless
 *    it is in `externalText` (ids shown from another TLK, which a probe may name), and the
 *    silent id has none.
 *  - a voice's name has a string.
 * Across the graph, one id has one string, no conversation's silent id is another's
 * string, and a voice's tag is no `existing` or `party` speaker's. Within a level, a voice
 * has one name, and conversations need distinct packages, resource ids and conditionals.
 */
ue3::Result<std::vector<GraphLevel>> readConversationGraph(
    std::string_view json, const std::set<int32_t> &externalText = {});

} // namespace melevel::app
