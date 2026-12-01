#pragma once

#include "app/conversation_probe.h"
#include "app/conversation_spec.h"

#include "ue3/compare.h"
#include "ue3/package.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <string>
#include <vector>

/**
 * The conversation writer's checks, as `add-conversation` makes them on the level it wrote:
 * read back against the spec, and compared with the host.
 */
namespace melevel::app {

/**
 * What in `level` doesn't match `spec`: each node's struct, links, line, length and bool,
 * and the start branch (the check, its splice, the played bool, the start, and before a
 * host start, the rejoin). With `probe`, each node is checked against its probe settings
 * too. Empty if everything matches. An error only if the level can't be read. A `spoken`
 * conversation has sound objects in place of face sets, which `checkAudio` checks.
 */
ue3::Result<std::vector<std::string>> checkConversation(
    const ConversationSpec &spec, const ue3::Package &level, ue3::Schemas &schemas,
    const ConversationProbe *probe = nullptr, bool spoken = false);

/**
 * What in a comparison of `host` with the written level shouldn't be there: a removed
 * export or import, or a changed export other than the spec's sequence, the spliced check
 * (`after`), the objects that linked to the host's start (`beforeStart`) and the shader
 * cache.
 */
ue3::Result<std::vector<std::string>> checkHostChanges(const ConversationSpec &spec,
                                                       const ue3::Package &host,
                                                       const ue3::PackageComparison &c,
                                                       ue3::Schemas &schemas);

/**
 * Where two of a level's conversations splice in at the same place (the same check and
 * output, or before the same start), the earlier in `conversations` is tried first: the
 * later one's check is reached from the earlier one's `False`. What doesn't hold.
 */
ue3::Result<std::vector<std::string>> checkSplicePriority(
    const std::vector<ConversationSpec> &conversations, const ue3::Package &level,
    ue3::Schemas &schemas);

} // namespace melevel::app
