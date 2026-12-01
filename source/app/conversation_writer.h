#pragma once

#include "app/conversation_probe.h"
#include "app/conversation_spec.h"
#include "app/voice_audio.h"

#include "ue3/package.h"
#include "ue3/package_diff.h"
#include "ue3/result.h"
#include "ue3/schema.h"

/**
 * The conversation writer: an unvoiced LE3 conversation, and a Kismet branch that starts
 * it, added to a host level. It does what `me-gamedata-export`'s `add-conversation` does
 * (`ConversationBuilder.cs`), with the same objects, names, numbers, imports and values,
 * so that the two levels pair export by export:
 *
 *  - a `_D` package holding a `BioConversation`, whose entry and reply structs are cloned
 *    from a template conversation and edited, and its `Node_Data_Sequence`;
 *  - for each node, LEC's dialogue-node recipe: a ConvNode, an Interp whose InterpData
 *    lasts the line's length, with a VO-elements track holding the line, an
 *    EndCurrentConvNode, and a SetBool on a StoryManager bool if the node sets one;
 *  - a check of the spec's conditional, spliced onto an output of an existing check
 *    (`after`) or in front of an existing conversation start (`beforeStart`); True sets
 *    the played bool, then preloads and plays the start.
 *
 * Two differences:
 *
 *  - LEC sets `ObjName` on the node sequence, an editor-only property that cooked schemas
 *    lack, so the writer can't write it and the game ignores it.
 *  - A spoken entry the player can skip is also a non-text line (`bNonTextLine`), so that
 *    it ends by itself (`entryNonTextLine`). `add-conversation` doesn't set it.
 */
namespace melevel::app {

struct ConversationEdits {
  ue3::PackageEdits edits;
  /** The new conversation, node sequence and start, as indices in the edited package. */
  ue3::ObjectIndex conversation = 0, nodeSequence = 0, start = 0, check = 0;
};

/**
 * The edits that add `spec`'s conversation to `host`. `templatePackage` holds the spec's
 * template conversation. `probe`, if given, holds settings for single nodes that the spec
 * doesn't have (`conversation_probe.h`); without it, every node is built plainly. `audio`,
 * if not empty, gives lines spoken audio (`voice_audio.h`): the conversation then has
 * sound objects and no face sets.
 */
ue3::Result<ConversationEdits> writeConversation(const ConversationSpec &spec,
                                                 const ue3::Package &host,
                                                 const ue3::Package &templatePackage,
                                                 ue3::Schemas &schemas,
                                                 const ConversationProbe *probe = nullptr,
                                                 const ConversationAudio *audio = nullptr);

} // namespace melevel::app
