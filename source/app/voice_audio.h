#pragma once

#include "app/conversation_probe.h"
#include "app/conversation_spec.h"

#include "kismet/builder.h"
#include "ue3/package.h"
#include "ue3/result.h"
#include "ue3/schema.h"
#include "ue3/wwise.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/**
 * Spoken audio for conversation lines (`docs/plans/2026-11-30-voice-audio.md`), by
 * vanilla's sound-object route: the conversation lists each line's male and female
 * `WwiseEvent` in `m_aMaleSoundObjects` and `m_aFemaleSoundObjects`, and has no face sets,
 * so no lip sync. For lines with new audio the writer adds, in the conversation's package:
 *
 *  - `Audio.<conversation>_vo`, a `WwiseBank`: the template conversation's bank with its
 *    sounds, actions and events taken out, and per line two sounds (male and female
 *    Shepard's), two Play actions and two events, `_m` and `_f`. An NPC's sounds go under
 *    the mixer that held most of the template's NPC sounds, and Shepard's under the
 *    template's `player_m` and `player_f` mixers, as vanilla's are
 *    (`docs/plans/2026-12-13-shepard-audio.md`);
 *  - per line a `WwiseStream` `<conversation>_<string id>_m_wav`, and `_f_wav` if it has a
 *    female recording, each WEM in the level's AFC; and the events
 *    `VO_<string id>_m_Play` and `_f_Play`, each listing all of the bank's streams.
 *
 * Event and bank ids are their names' Wwise ids. A line's length is its longer recording's
 * plus 0.55 s, and an entry with audio isn't a non-text line, since it has VO. Vanilla's
 * events aren't imported: in game, a line playing imported events was silent
 * (`docs/debugging.md`).
 */
namespace melevel::app {

/** How much longer a line runs than its audio, as vanilla's lines do (0.52 to 0.57 s). */
constexpr double kAudioTail = 0.55;

/** One recording: a WEM, its header, and where it is in the AFC. */
struct Recording {
  std::vector<uint8_t> wem;
  ue3::wwise::WemInfo info;
  /** Set when the level's AFC is laid out. */
  uint32_t offset = 0;
};

/** One line's audio. */
struct LineAudio {
  int32_t node = 0;
  int32_t strRef = 0;
  /** A reply: Shepard's line, whose sounds go under the player mixers. */
  bool reply = false;
  /** The speaker's index (`kPlayerSpeaker` for a reply), which orders the arrays. */
  int32_t speaker = 0;
  Recording male;
  /** A female Shepard's, if it differs. */
  std::optional<Recording> female;

  /** The recording a gender (0 male, 1 female) plays. */
  const Recording &of(int gender) const { return gender && female ? *female : male; }
  /** The longer recording's length. */
  double seconds() const;
};

/** A conversation's audio, and the AFC its lines' WEMs are in. */
struct ConversationAudio {
  /** In the sound objects' order. */
  std::vector<LineAudio> lines;
  /** The AFC's name, without `.afc`: what each stream's `Filename` says. */
  std::string afc;
  bool empty() const { return lines.empty(); }
};

/**
 * The probe's audio for `spec`'s entries and replies: WAVs written as PCM WEMs, WEMs as
 * they are (less Wwise 2026's `hash` chunk). Files are relative to `probeFolder`.
 *
 * In vanilla's order: replies first, then entries by speaker index, each group in list
 * order; reversed if the probe says. Refused: audio on a string another node of the
 * conversation shows (the engine finds a line's event by its string id), or on external
 * text (vanilla's own lines have events of that name).
 */
ue3::Result<std::vector<LineAudio>> readLineAudio(const ConversationSpec &spec,
                                                  const ConversationProbe *probe,
                                                  const std::filesystem::path &probeFolder);

/** `spec` with each line's length its audio's plus `kAudioTail`. */
ConversationSpec withAudioLengths(const ConversationSpec &spec,
                                  const std::vector<LineAudio> &lines);
/** `probe` (or none) with each line set not to be a non-text line, unless it says. */
ConversationProbe withAudioProbe(const ConversationProbe *probe,
                                 const std::vector<LineAudio> &lines);

/** The bank's name for a conversation. */
std::string audioBankName(const ConversationSpec &spec);

/**
 * Writes `audio`'s bank, streams and events under the conversation's package `pkg`, and
 * returns each line's male and female event, in `audio.lines`' order.
 */
ue3::Result<std::vector<std::pair<ue3::ObjectIndex, ue3::ObjectIndex>>>
writeAudio(kismet::KismetBuilder &k, const ConversationSpec &spec,
           const ConversationAudio &audio, const ue3::Package &templatePackage,
           ue3::ObjectIndex pkg);

/**
 * The problems with a conversation's audio in `level`: the sound-object arrays, no face
 * sets, and each event through the bank to its sound, the sound's mixer (the one the
 * writer picks from `templatePackage`'s bank, listing it as a child), and its bytes in
 * `afc`.
 */
ue3::Result<std::vector<std::string>> checkAudio(const ConversationSpec &spec,
                                                 const ConversationAudio &audio,
                                                 const ue3::Package &level,
                                                 const ue3::Package &templatePackage,
                                                 ue3::Schemas &schemas,
                                                 const std::vector<uint8_t> &afc);

} // namespace melevel::app
