#pragma once

#include "app/conversation_spec.h"

#include "ue3/result.h"

#include <string>
#include <string_view>
#include <vector>

/**
 * Reading `conversation-graph.json`, the study's conversation graph (schema version 2,
 * study `src/storylet/compile/convgraph.ts`): a change set's conversations, grouped by host
 * level, so that each level is built once.
 *
 * The reader keeps the study's rules (unknown keys refused, every key needed, null for
 * none) and the writer's (`checkConversationSpec`). It refuses, for now, what the writer
 * can't build yet: LE2, speakers other than the owner and Shepard, `REPLY_DIALOGEND`, and
 * gendered strings.
 */
namespace melevel::app {

struct GraphLevel {
  /** The host level's path under BioGame. */
  std::string level;
  /** In the file's order, which is the order they are built in. */
  std::vector<ConversationSpec> conversations;
};

/**
 * Reads the file. Each conversation's strings are checked and dropped: every spoken node's
 * text and every paraphrase but the silent id has a string, and the silent id has none.
 * Within a level, conversations need distinct packages, resource ids and conditionals.
 */
ue3::Result<std::vector<GraphLevel>> readConversationGraph(std::string_view json);

} // namespace melevel::app
