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
 *    sounds, actions and events taken out, the mixer that held its lines' sounds holding
 *    ours instead, and per line two sounds on one source, two Play actions and two
 *    events, `_m` and `_f`;
 *  - per line a `WwiseStream`, its WEM in the level's AFC, and the events
 *    `VO_<string id>_m_Play` and `_f_Play`, each listing all of the bank's streams.
 *
 * Event and bank ids are their names' Wwise ids. A line can instead play vanilla's events,
 * imported (`soundEvents`). Its length is the audio's plus 0.55 s, and it isn't a non-text
 * line, since it has VO.
 */
namespace melevel::app {

/** How much longer a line runs than its audio, as vanilla's lines do (0.52 to 0.57 s). */
constexpr double kAudioTail = 0.55;

/** One line's audio. */
struct LineAudio {
  int32_t node = 0;
  int32_t strRef = 0;
  /** New audio: the WEM, and its header. */
  std::vector<uint8_t> wem;
  ue3::wwise::WemInfo info;
  /** Or vanilla's events (male, female), imported. */
  std::vector<std::string> events;
  /** The audio's length. */
  double seconds = 0;
  /** Where `wem` is in the AFC, set when the level's AFC is laid out. */
  uint32_t offset = 0;
};

/** A conversation's audio, and the AFC its new lines' WEMs are in. */
struct ConversationAudio {
  std::vector<LineAudio> lines;
  /** The AFC's name, without `.afc`: what each stream's `Filename` says. */
  std::string afc;
  bool empty() const { return lines.empty(); }
};

/**
 * The probe's audio for `spec`'s entries: WAVs written as PCM WEMs, WEMs as they are
 * (less Wwise 2026's `hash` chunk), and vanilla events' lengths from the template package.
 * Files are relative to `probeFolder`.
 */
ue3::Result<std::vector<LineAudio>> readLineAudio(const ConversationSpec &spec,
                                                  const ConversationProbe *probe,
                                                  const std::filesystem::path &probeFolder,
                                                  const ue3::Package &templatePackage,
                                                  ue3::Schemas &schemas);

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
 * sets, and for new audio each event through the bank to its bytes in `afc`.
 */
ue3::Result<std::vector<std::string>> checkAudio(const ConversationSpec &spec,
                                                 const ConversationAudio &audio,
                                                 const ue3::Package &level,
                                                 ue3::Schemas &schemas,
                                                 const std::vector<uint8_t> &afc);

} // namespace melevel::app
