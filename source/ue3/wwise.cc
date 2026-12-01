#include "ue3/wwise.h"

#include "ue3/reader.h"
#include "ue3/writer.h"

#include <algorithm>
#include <cstring>
#include <optional>

namespace ue3::wwise {

namespace {

constexpr uint16_t kFormatPcm = 0xFFFE;
constexpr uint16_t kFormatVorbis = 0xFFFF;
// Wwise's channel config for mono: one channel, the standard type, the centre speaker.
constexpr uint32_t kMonoConfig = 0x00004101;
// A sound body's size, and where its fields are (docs/plans/2026-11-30-voice-audio.md).
constexpr size_t kSoundSize = 45;
constexpr size_t kSoundParentAt = 21;

uint32_t u32At(std::span<const uint8_t> b, size_t at)
{
  uint32_t v = 0;
  std::memcpy(&v, b.data() + at, 4);
  return v;
}

void putU32(std::vector<uint8_t> &b, size_t at, uint32_t v)
{
  std::memcpy(b.data() + at, &v, 4);
}

/** A RIFF file's chunks: tag, offset of the payload, and size. */
struct RiffChunk {
  std::string tag;
  size_t at = 0;
  uint32_t size = 0;
};

Result<std::vector<RiffChunk>> riffChunks(std::span<const uint8_t> file, std::string_view what)
{
  if (file.size() < 12 || std::memcmp(file.data(), "RIFF", 4) != 0 ||
      std::memcmp(file.data() + 8, "WAVE", 4) != 0) {
    return Error(std::string(what) + " isn't a RIFF WAVE file");
  }
  std::vector<RiffChunk> out;
  size_t at = 12;
  while (at + 8 <= file.size()) {
    RiffChunk c;
    c.tag.assign(reinterpret_cast<const char *>(file.data() + at), 4);
    c.size = u32At(file, at + 4);
    c.at = at + 8;
    if (c.at + c.size > file.size()) {
      return Error(std::string(what) + "'s " + c.tag + " chunk runs past the end");
    }
    out.push_back(c);
    at = c.at + c.size + (c.size & 1);
  }
  return out;
}

const RiffChunk *chunk(const std::vector<RiffChunk> &chunks, std::string_view tag)
{
  for (const RiffChunk &c : chunks) {
    if (c.tag == tag) {
      return &c;
    }
  }
  return nullptr;
}

} // namespace

uint32_t id(std::string_view name)
{
  uint32_t h = 2166136261u;
  for (char c : name) {
    char low = (c >= 'A' && c <= 'Z') ? char(c - 'A' + 'a') : c;
    h *= 16777619u;
    h ^= uint8_t(low);
  }
  return h;
}

Result<Pcm> readWav(std::span<const uint8_t> wav)
{
  UE3_TRY_ASSIGN(std::vector<RiffChunk> chunks, riffChunks(wav, "the WAV"));
  const RiffChunk *fmt = chunk(chunks, "fmt ");
  const RiffChunk *data = chunk(chunks, "data");
  if (!fmt || !data || fmt->size < 16) {
    return Error("the WAV has no fmt or data chunk");
  }
  ByteReader r(wav, fmt->at);
  uint16_t format = r.u16();
  Pcm pcm;
  pcm.channels = r.u16();
  pcm.rate = r.u32();
  r.u32(); // bytes per second
  r.u16(); // block align
  uint16_t bits = r.u16();
  if (format != 1 || bits != 16 || pcm.channels == 0 || pcm.rate == 0) {
    return Error("the WAV isn't 16-bit PCM (format " + std::to_string(format) + ", " +
                 std::to_string(bits) + " bits)");
  }
  pcm.samples.resize(data->size / 2);
  std::memcpy(pcm.samples.data(), wav.data() + data->at, pcm.samples.size() * 2);
  return pcm;
}

Result<std::vector<uint8_t>> pcmWem(const Pcm &pcm)
{
  if (pcm.channels != 1) {
    return Error("only mono audio is written, not " + std::to_string(pcm.channels) +
                 " channels");
  }
  uint32_t dataSize = uint32_t(pcm.samples.size() * 2);
  ByteWriter w;
  w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>("RIFF"), 4));
  w.u32(0); // set below
  w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>("WAVEfmt "), 8));
  w.u32(24);
  w.u16(kFormatPcm);
  w.u16(1);
  w.u32(pcm.rate);
  w.u32(pcm.rate * 2);
  w.u16(2);  // block align
  w.u16(16); // bits
  w.u16(6);  // extra size
  w.u16(16); // valid bits
  w.u32(kMonoConfig);
  // The samples start on a 16-byte boundary, as in Wwise's files.
  size_t junk = (16 - (w.pos() + 8 + 8) % 16) % 16;
  w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>("junk"), 4));
  w.u32(uint32_t(junk));
  for (size_t i = 0; i < junk; i++) {
    w.u8(0);
  }
  w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>("data"), 4));
  w.u32(dataSize);
  w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(pcm.samples.data()),
                                   dataSize));
  std::vector<uint8_t> out = std::move(w).take();
  putU32(out, 4, uint32_t(out.size() - 8));
  return out;
}

Result<WemInfo> readWem(std::span<const uint8_t> wem)
{
  UE3_TRY_ASSIGN(std::vector<RiffChunk> chunks, riffChunks(wem, "the WEM"));
  const RiffChunk *fmt = chunk(chunks, "fmt ");
  const RiffChunk *data = chunk(chunks, "data");
  if (!fmt || !data || fmt->size < 24) {
    return Error("the WEM has no fmt or data chunk");
  }
  ByteReader r(wem, fmt->at);
  uint16_t format = r.u16();
  WemInfo info;
  info.channels = r.u16();
  info.rate = r.u32();
  r.u32();
  uint16_t align = r.u16();
  if (format == kFormatPcm) {
    info.plugin = kPcm;
    info.samples = align ? data->size / align : 0;
  }
  else if (format == kFormatVorbis && fmt->size >= 0x1C) {
    // The vorb header follows the extensible fields; its first word is the sample count.
    info.plugin = kVorbis;
    info.samples = u32At(wem, fmt->at + 0x18);
  }
  else {
    return Error("the WEM is neither PCM nor Vorbis (format " + hex(format, 4) + ")");
  }
  if (info.rate == 0 || info.samples == 0) {
    return Error("the WEM has no samples");
  }
  return info;
}

Result<std::vector<uint8_t>> withoutHash(std::span<const uint8_t> wem)
{
  UE3_TRY_ASSIGN(std::vector<RiffChunk> chunks, riffChunks(wem, "the WEM"));
  std::vector<uint8_t> out(wem.begin(), wem.begin() + 12);
  for (const RiffChunk &c : chunks) {
    if (c.tag == "hash") {
      continue;
    }
    size_t end = c.at + c.size + (c.size & 1);
    out.insert(out.end(), wem.begin() + std::ptrdiff_t(c.at - 8),
               wem.begin() + std::ptrdiff_t(std::min(end, wem.size())));
  }
  putU32(out, 4, uint32_t(out.size() - 8));
  return out;
}

uint32_t Bank::bankId() const
{
  return chunks.empty() || chunks[0].data.size() < 12 ? 0 : u32At(chunks[0].data, 4);
}

uint32_t Bank::language() const
{
  return chunks.empty() || chunks[0].data.size() < 12 ? 0 : u32At(chunks[0].data, 8);
}

void Bank::setBankId(uint32_t v)
{
  if (!chunks.empty() && chunks[0].data.size() >= 12) {
    putU32(chunks[0].data, 4, v);
  }
}

void Bank::setLanguage(uint32_t v)
{
  if (!chunks.empty() && chunks[0].data.size() >= 12) {
    putU32(chunks[0].data, 8, v);
  }
}

Result<Bank> readBank(std::span<const uint8_t> bnk)
{
  Bank bank;
  ByteReader r(bnk);
  bool haveHirc = false;
  while (r.pos() < bnk.size() && !r.failed()) {
    std::span<const uint8_t> tag = r.bytes(4);
    uint32_t size = r.u32();
    std::span<const uint8_t> data = r.bytes(size);
    if (r.failed()) {
      break;
    }
    std::string t(reinterpret_cast<const char *>(tag.data()), 4);
    if (t != "HIRC") {
      bank.chunks.push_back({t, std::vector<uint8_t>(data.begin(), data.end())});
      continue;
    }
    haveHirc = true;
    ByteReader h(data);
    uint32_t n = h.u32();
    for (uint32_t i = 0; i < n && !h.failed(); i++) {
      HircObject o;
      o.type = HircType(h.u8());
      uint32_t length = h.u32();
      o.id = h.u32();
      if (length < 4) {
        return Error("a HIRC object shorter than its id");
      }
      std::span<const uint8_t> body = h.bytes(length - 4);
      o.body.assign(body.begin(), body.end());
      bank.objects.push_back(std::move(o));
    }
    UE3_TRY(h.status());
    if (h.pos() != data.size()) {
      return Error("the HIRC chunk has bytes after its objects");
    }
  }
  UE3_TRY(r.status());
  if (bank.chunks.empty() || bank.chunks[0].tag != "BKHD" || bank.chunks[0].data.size() < 12) {
    return Error("the bank doesn't start with BKHD");
  }
  if (u32At(bank.chunks[0].data, 0) != kBankVersion) {
    return Error("the bank's version is " + std::to_string(u32At(bank.chunks[0].data, 0)) +
                 ", not " + std::to_string(kBankVersion));
  }
  if (!haveHirc) {
    return Error("the bank has no HIRC chunk");
  }
  return bank;
}

std::vector<uint8_t> writeBank(const Bank &bank)
{
  ByteWriter w;
  auto put = [&](std::string_view tag, const std::vector<uint8_t> &data) {
    w.bytes(std::span<const uint8_t>(reinterpret_cast<const uint8_t *>(tag.data()), 4));
    w.u32(uint32_t(data.size()));
    w.bytes(data);
  };
  ByteWriter h;
  h.u32(uint32_t(bank.objects.size()));
  for (const HircObject &o : bank.objects) {
    h.u8(uint8_t(o.type));
    h.u32(uint32_t(o.body.size() + 4));
    h.u32(o.id);
    h.bytes(o.body);
  }
  for (size_t i = 0; i < bank.chunks.size(); i++) {
    put(bank.chunks[i].tag, bank.chunks[i].data);
    if (i == 0) {
      put("HIRC", h.data());
    }
  }
  return std::move(w).take();
}

Result<SoundFields> readSound(const HircObject &sound)
{
  if (sound.type != HircType::Sound || sound.body.size() != kSoundSize) {
    return Error("object " + std::to_string(sound.id) + " isn't a sound of vanilla's layout");
  }
  SoundFields f;
  f.plugin = u32At(sound.body, 0);
  f.streamType = sound.body[4];
  f.source = u32At(sound.body, 5);
  f.inMemorySize = u32At(sound.body, 9);
  f.sourceBits = sound.body[13];
  f.parent = u32At(sound.body, kSoundParentAt);
  return f;
}

Result<HircObject> withSound(HircObject sound, const SoundFields &f)
{
  UE3_TRY(readSound(sound).status());
  putU32(sound.body, 0, f.plugin);
  sound.body[4] = f.streamType;
  putU32(sound.body, 5, f.source);
  putU32(sound.body, 9, f.inMemorySize);
  sound.body[13] = f.sourceBits;
  putU32(sound.body, kSoundParentAt, f.parent);
  return sound;
}

Result<ActionFields> readPlayAction(const HircObject &action)
{
  const std::vector<uint8_t> &b = action.body;
  // Type 0x0403 (Play, on the game object), the target, not a bus, no properties or
  // ranges, the fade curve, then the bank.
  if (action.type != HircType::Action || b.size() != 14 || b[0] != 0x03 || b[1] != 0x04) {
    return Error("object " + std::to_string(action.id) + " isn't a Play action");
  }
  return ActionFields{u32At(b, 2), u32At(b, 10)};
}

HircObject playAction(uint32_t id, const ActionFields &f)
{
  HircObject o;
  o.type = HircType::Action;
  o.id = id;
  o.body = {0x03, 0x04, 0, 0, 0, 0, 0x00, 0x00, 0x00, 0x04, 0, 0, 0, 0};
  putU32(o.body, 2, f.target);
  putU32(o.body, 10, f.bank);
  return o;
}

Result<std::vector<uint32_t>> readEvent(const HircObject &event)
{
  const std::vector<uint8_t> &b = event.body;
  if (event.type != HircType::Event || b.empty() || b.size() != 1 + size_t(b[0]) * 4) {
    return Error("object " + std::to_string(event.id) + " isn't an event");
  }
  std::vector<uint32_t> out;
  for (size_t i = 0; i < b[0]; i++) {
    out.push_back(u32At(b, 1 + i * 4));
  }
  return out;
}

HircObject event(uint32_t id, const std::vector<uint32_t> &actions)
{
  HircObject o;
  o.type = HircType::Event;
  o.id = id;
  o.body.push_back(uint8_t(actions.size()));
  for (uint32_t a : actions) {
    o.body.resize(o.body.size() + 4);
    putU32(o.body, o.body.size() - 4, a);
  }
  return o;
}

Result<Children> readChildren(const HircObject &mixer)
{
  // The list is the body's last field: a count, then that many ids.
  const std::vector<uint8_t> &b = mixer.body;
  if (mixer.type != HircType::ActorMixer) {
    return Error("object " + std::to_string(mixer.id) + " isn't an actor-mixer");
  }
  std::optional<Children> found;
  for (size_t n = 0; 4 + n * 4 <= b.size(); n++) {
    size_t at = b.size() - 4 - n * 4;
    if (u32At(b, at) == n) {
      if (found) {
        return Error("actor-mixer " + std::to_string(mixer.id) +
                     "'s children can be read two ways");
      }
      Children c;
      c.at = at;
      for (size_t i = 0; i < n; i++) {
        c.ids.push_back(u32At(b, at + 4 + i * 4));
      }
      found = std::move(c);
    }
  }
  if (!found) {
    return Error("actor-mixer " + std::to_string(mixer.id) + " has no list of children");
  }
  return *found;
}

Result<HircObject> withChildren(const HircObject &mixer, const std::vector<uint32_t> &ids)
{
  UE3_TRY_ASSIGN(Children c, readChildren(mixer));
  HircObject out = mixer;
  out.body.resize(c.at + 4 + ids.size() * 4);
  putU32(out.body, c.at, uint32_t(ids.size()));
  for (size_t i = 0; i < ids.size(); i++) {
    putU32(out.body, c.at + 4 + i * 4, ids[i]);
  }
  return out;
}

} // namespace ue3::wwise
