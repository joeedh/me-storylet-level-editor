#pragma once

#include "app/conversation_probe.h"
#include "app/conversation_spec.h"

#include "ue3/package.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/**
 * A default camera for voice lines (`docs/plans/2026-11-30-voice-camera.md`). A voice has no
 * actor on the stage, so with no camera track the game aims at its invisible actor. Each
 * line a voice speaks gets a switch to one of the bound stage's cameras instead, chosen
 * from the shots vanilla's own conversation on the `startLike` start uses.
 *
 * A stage's cameras are named `cam<A>_<B>_<C>`: A is usually the node framed, B the node
 * looked past (0 for none), C a variant. Nodes are bound on the start (`Node1` and up); the
 * player and the owner are each on at most one.
 */
namespace melevel::app {

/** A camera's name read as `cam<A>_<B>_<C>`, any case; C is anything non-empty. */
struct CameraName {
  int32_t framed = 0;
  int32_t past = 0;
  std::string variant;
};
std::optional<CameraName> readCameraName(std::string_view name);

/** What the choice has to go on, for the line's listener. */
struct CameraCandidates {
  /** The stage's cameras. */
  std::vector<std::string> cameras;
  /** How often vanilla's conversation switches to each camera on the listener's own lines
   *  (its first camera on each line), counting only cameras in `cameras`. */
  std::map<std::string, int32_t> vanillaUses;
  /** The listener's node, and the other principal's (the owner's or the player's). */
  std::optional<int32_t> node, other;
};

struct CameraChoice {
  /** Empty for none. */
  std::string camera;
  /** "vanilla" or "name"; for none, why. */
  std::string reason;
  /** For "vanilla", how often vanilla used it. */
  int32_t uses = 0;
};

/**
 * The camera for a line spoken to a listener:
 *  1. of the cameras vanilla uses on the listener's lines, those named for the listener's
 *     node if any, else all of them; the most used, then the first by name;
 *  2. else by name, a camera framing the listener's node, then the other principal's: B
 *     the other node first, then 0, then any; then the lowest numeric C, then the name;
 *  3. else none, reason "no camera frames the listener".
 */
CameraChoice chooseCamera(const CameraCandidates &c);

/** A voice line's camera, by node id. */
struct VoiceCamera {
  int32_t node = 0;
  CameraChoice choice;
};

/**
 * The camera of every entry `spec`'s voices speak, unless the probe gives that node one.
 * Each reads, from `host` and `templatePackage`:
 *  - the stage: on `startLike`'s `Stage` link, a placed `BioStage` whose archetype lists
 *    `m_aCameraList`; with `stage: owner`, none is bound;
 *  - the nodes: on `startLike`'s `NodeN` links, the player's (`SeqVar_Player`), the
 *    owner's (the variable on `Owner`, or one finding the same tag), and a speaker's (a
 *    variable finding its tag);
 *  - vanilla's shots: `startLike`'s conversation in the template, each non-ambient line's
 *    `BioSeqEvt_ConvNode` in the template, else the host, and the first camera of the
 *    switch tracks on its `InterpData`. Shepard's replies are the player's lines, entries
 *    the owner speaks the owner's.
 * A line with no camera has a reason: "no stage bound", "no stage in the level", "no
 * cameras", or `chooseCamera`'s.
 */
ue3::Result<std::vector<VoiceCamera>> voiceCameras(const ConversationSpec &spec,
                                                   const ue3::Package &host,
                                                   const ue3::Package &templatePackage,
                                                   ue3::Schemas &schemas,
                                                   const ConversationProbe *probe);

/** `probe` with each chosen camera as its node's `switchCamera`. */
ConversationProbe withVoiceCameras(const ConversationProbe *probe,
                                   const std::vector<VoiceCamera> &cameras);

} // namespace melevel::app
