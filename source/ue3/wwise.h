#pragma once

#include "ue3/result.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/**
 * Wwise's files as LE3 uses them (Wwise 2019.1): ids, WEM audio, and sound banks of
 * version 134. A conversation's voice is a chain of bank objects, event → action →
 * sound → source, the source being a WEM in an audio file (`.afc`); see
 * `docs/plans/2026-11-30-voice-audio.md`.
 */
namespace ue3::wwise {

/** The bank version LE3's banks have, and the only one written. */
constexpr uint32_t kBankVersion = 134;

/** HIRC object types. */
enum class HircType : uint8_t {
  Sound = 2,
  Action = 3,
  Event = 4,
  ActorMixer = 7,
};

/** A plugin id: a sound's codec. */
constexpr uint32_t kPcm = 0x00010001;
constexpr uint32_t kVorbis = 0x00040001;

/** Wwise's id for a name: FNV-1, 32 bits, of the name in lower case. */
uint32_t id(std::string_view name);

/** 16-bit PCM samples, interleaved. */
struct Pcm {
  uint16_t channels = 0;
  uint32_t rate = 0;
  std::vector<int16_t> samples;
};

/** Reads a WAV file holding 16-bit PCM. Anything else is refused. */
Result<Pcm> readWav(std::span<const uint8_t> wav);

/**
 * A WEM of mono PCM, laid out as Wwise writes one (`fmt` WAVE_FORMAT_EXTENSIBLE with
 * Wwise's channel config, `junk` aligning the samples to 16 bytes, `data`), without the
 * `hash` chunk Wwise 2026 adds. Only mono is written.
 */
Result<std::vector<uint8_t>> pcmWem(const Pcm &pcm);

/** What a WEM's header says. */
struct WemInfo {
  /** `kPcm` or `kVorbis`. */
  uint32_t plugin = 0;
  uint16_t channels = 0;
  uint32_t rate = 0;
  uint32_t samples = 0;

  double seconds() const { return rate ? double(samples) / rate : 0; }
};

/** Reads a WEM's header: PCM (format 0xFFFE) or Vorbis (0xFFFF). */
Result<WemInfo> readWem(std::span<const uint8_t> wem);

/** The WEM without its `hash` chunk, which Wwise 2019's files don't have. */
Result<std::vector<uint8_t>> withoutHash(std::span<const uint8_t> wem);

/** One object in a bank's HIRC chunk. */
struct HircObject {
  HircType type{};
  uint32_t id = 0;
  /** What follows the id. */
  std::vector<uint8_t> body;
};

/** A bank: its chunks in order, with HIRC read into objects. */
struct Bank {
  struct Chunk {
    std::string tag;
    std::vector<uint8_t> data;
  };
  /** Every chunk but HIRC, which `objects` holds; HIRC is written after BKHD. */
  std::vector<Chunk> chunks;
  std::vector<HircObject> objects;

  /** The id in BKHD. */
  uint32_t bankId() const;
  /** The language id in BKHD. */
  uint32_t language() const;
  void setBankId(uint32_t id);
  void setLanguage(uint32_t id);
};

/** Reads a `.bnk`. Only version 134 is read. */
Result<Bank> readBank(std::span<const uint8_t> bnk);
std::vector<uint8_t> writeBank(const Bank &bank);

/** A sound's fields, read from or written into vanilla's 45-byte body. */
struct SoundFields {
  uint32_t plugin = 0;
  uint8_t streamType = 0;
  uint32_t source = 0;
  uint32_t inMemorySize = 0;
  uint8_t sourceBits = 0;
  uint32_t parent = 0;
};
Result<SoundFields> readSound(const HircObject &sound);
/** `sound` with `fields` written into its body. */
Result<HircObject> withSound(HircObject sound, const SoundFields &fields);

/** A Play action's sound and bank. */
struct ActionFields {
  uint32_t target = 0;
  uint32_t bank = 0;
};
Result<ActionFields> readPlayAction(const HircObject &action);
/** A Play action on `target`, as vanilla's VO banks write one. */
HircObject playAction(uint32_t id, const ActionFields &fields);

/** An event's actions. */
Result<std::vector<uint32_t>> readEvent(const HircObject &event);
HircObject event(uint32_t id, const std::vector<uint32_t> &actions);

/** The children an actor-mixer lists, and where the list starts in its body. */
struct Children {
  size_t at = 0;
  std::vector<uint32_t> ids;
};
Result<Children> readChildren(const HircObject &mixer);
/** `mixer` listing `ids` as its children. */
Result<HircObject> withChildren(const HircObject &mixer, const std::vector<uint32_t> &ids);

} // namespace ue3::wwise
