#pragma once

#include "app/conversation_graph.h"
#include "app/conversation_probe.h"

#include "ue3/package.h"
#include "ue3/package_diff.h"
#include "ue3/result.h"
#include "ue3/schema.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

/**
 * Voice speakers: a conversation speaker with no actor in the level, such as a voice on
 * the radio or in Shepard's head (`docs/plans/2026-11-29-voice-speakers.md`). The level
 * pass adds one invisible `SFXPointOfInterest` per voice tag, as vanilla's radio and dream
 * voices are, before the level's conversations are written; each conversation then finds
 * it by tag like an `existing` speaker.
 *
 *  - The POI: class `SFXGame.SFXPointOfInterest`, outer `PersistentLevel`, named
 *    `SFXPointOfInterest_N`, flags `0x0207000100000000`; its data a state frame, NetIndex
 *    -1, then `Modules`, `location` and `Tag`.
 *  - Its module: an `SFXSimpleUseModule` named `tempSelectionModule`, archetype
 *    `SFXGame.Default__SFXPointOfInterest.tempSelectionModule`, NetIndex -1, with
 *    `m_srGameName` (the name a subtitle shows) when the voice has one, and
 *    `m_bTargetable` false.
 *  - The POI's index is appended to `PersistentLevel`'s `Actors`.
 */
namespace melevel::app {

struct VoiceActor {
  /** As the graph gives it; the POI's tag is split like any name. */
  std::string tag;
  std::optional<int32_t> name;
  std::array<float, 3> location{};
  /** Where it was put: "stage" (above the host start's stage), "origin" or "probe". */
  std::string placed;
};

/** How far above its stage a voice is put, as vanilla's are, like a ceiling speaker. */
inline constexpr float kVoiceAboveStage = 200.f;

/**
 * The voices of a level's conversations, one per tag (ignoring case), each placed:
 * by the probe if it gives a location, else 200 units above the `BioStage` on the `Stage`
 * link of the first such conversation's `startLike` start, else at the origin. Refuses a
 * tag the host already gives an actor in its `Actors`, and conversations whose probes
 * place one voice differently.
 */
ue3::Result<std::vector<VoiceActor>> levelVoices(const GraphLevel &level,
                                                 const ue3::Package &host,
                                                 ue3::Schemas &schemas, const Probe &probe);

/** The edits adding `voices` to `host`: their imports, POIs and modules, and the actors. */
ue3::Result<ue3::PackageEdits> writeVoiceActors(const std::vector<VoiceActor> &voices,
                                                const ue3::Package &host,
                                                ue3::Schemas &schemas);

/**
 * The problems with `level`'s voices: for each, exactly one actor in `Actors` with the tag,
 * a POI with the location, whose one module has the name and `m_bTargetable` false.
 */
ue3::Result<std::vector<std::string>> checkVoiceActors(const std::vector<VoiceActor> &voices,
                                                       const ue3::Package &level,
                                                       ue3::Schemas &schemas);

/**
 * Whether the Level export of `host` and `level` differs only by actors appended to
 * `Actors`, each a new POI with one of `voices`' tags. `checkHostChanges` reports the
 * Level as changed; this accounts for it.
 */
ue3::Result<bool> levelChangedOnlyByVoices(const std::vector<VoiceActor> &voices,
                                           const ue3::Package &host,
                                           const ue3::Package &level, ue3::Schemas &schemas);

} // namespace melevel::app
