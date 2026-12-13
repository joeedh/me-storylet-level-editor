#include "app/voice_audio.h"

#include "app/export_reader.h"

#include "ue3/file.h"
#include "ue3/package_builder.h"
#include "ue3/properties.h"
#include "ue3/reader.h"
#include "ue3/values.h"
#include "ue3/writer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace melevel::app {

namespace {

using namespace ue3;
using namespace ue3::values;
namespace ww = ue3::wwise;

// Vanilla's flags on a conversation's audio package, banks and events, and streams.
constexpr uint64_t kAudioPackageFlags = 0x0007000400000000ull;
constexpr uint64_t kBankFlags = 0x000F000400080000ull;
constexpr uint64_t kStreamFlags = 0x0007000400080000ull;
// A bulk data record: flags, size, size on disk, offset. Flag 1: the data is in another file.
constexpr size_t kBulkHeader = 16;
constexpr uint32_t kBulkInOtherFile = 1;

std::string eventName(int32_t strRef, char gender)
{
  return "VO_" + std::to_string(strRef) + "_" + gender + "_Play";
}

std::string streamName(const ConversationSpec &spec, int32_t strRef, char gender)
{
  return spec.name + "_" + std::to_string(strRef) + "_" + gender + "_wav";
}

std::vector<uint8_t> bulk(uint32_t flags, std::span<const uint8_t> payload, uint32_t size,
                          uint32_t offset)
{
  ByteWriter w;
  w.u32(flags);
  w.u32(size);
  w.u32(size);
  w.u32(offset);
  w.bytes(payload);
  return std::move(w).take();
}

/** The export at `path` (any case) of class `className`, or 0. */
ObjectIndex exportAt(const Package &p, std::string_view path, std::string_view className)
{
  for (size_t i = 0; i < p.exports.size(); i++) {
    if (lowerAscii(p.objectPath(ObjectIndex(i + 1))) == lowerAscii(path) &&
        p.className(p.exports[i].classIndex) == className) {
      return ObjectIndex(i + 1);
    }
  }
  return 0;
}

/** The template conversation's bank: `<its package>.Audio.<a bank>`, the only one there. */
Result<ObjectIndex> templateBank(const Package &tpl, const ConversationSpec &spec)
{
  std::string pkg = spec.templateConversation.substr(0, spec.templateConversation.find('.'));
  std::vector<ObjectIndex> found;
  for (size_t i = 0; i < tpl.exports.size(); i++) {
    ObjectIndex at = ObjectIndex(i + 1);
    std::string path = lowerAscii(tpl.objectPath(at));
    if (tpl.className(tpl.exports[i].classIndex) == "WwiseBank" &&
        path.rfind(lowerAscii(pkg) + ".audio.", 0) == 0) {
      found.push_back(at);
    }
  }
  if (found.size() != 1) {
    return Error("expected one bank in " + pkg + ".Audio, the template conversation's, found " +
                 std::to_string(found.size()));
  }
  return found[0];
}

/** A bank export's `.bnk`, after its bulk data record. */
Result<std::span<const uint8_t>> bankBytes(ExportReader &r, ObjectIndex bank)
{
  UE3_TRY_ASSIGN(std::span<const uint8_t> binary, r.binary(bank));
  ByteReader b(binary);
  uint32_t flags = b.u32();
  uint32_t size = b.u32();
  UE3_TRY(b.status());
  if (flags != 0 || binary.size() != kBulkHeader + size) {
    return Error("the bank " + r.package().objectPath(bank) + " isn't stored in the package");
  }
  return binary.subspan(kBulkHeader);
}

/** Whose sounds a mixer holds: an NPC's, or male or female Shepard's. */
enum MixerKind { kNpcMixer = 0, kPlayerMaleMixer = 1, kPlayerFemaleMixer = 2 };
const char *const kMixerKinds[3] = {"an NPC's", "player_m", "player_f"};

/** The kind of mixer a line's sound for `gender` goes under. */
int mixerKind(const LineAudio &l, int gender)
{
  return l.reply ? kPlayerMaleMixer + gender : kNpcMixer;
}

/**
 * The template bank's mixer for each kind of sound (0 if it has none), and one of that
 * mixer's sounds of that kind, to model ours on. A sound's kind is its stream's speaker,
 * the second field of the stream's name (`en-us,player_m,<conversation>,<line>`).
 */
struct Mixers {
  uint32_t mixer[3] = {};
  ww::HircObject sample[3];
};

Result<Mixers> templateMixers(const Package &tpl, Schemas &schemas, const ww::Bank &bank)
{
  ExportReader r(tpl, schemas);
  std::map<uint32_t, std::string> speakers;
  for (size_t i = 0; i < tpl.exports.size(); i++) {
    ObjectIndex at = ObjectIndex(i + 1);
    if (tpl.className(tpl.exports[i].classIndex) != "WwiseStream") {
      continue;
    }
    const Property *id = r.find(at, "Id");
    std::string name = tpl.objectPath(at);
    name = name.substr(name.rfind('.') + 1);
    size_t comma = name.find(',');
    if (id && comma != std::string::npos) {
      size_t end = name.find(',', comma + 1);
      speakers[uint32_t(id->value.i)] = name.substr(comma + 1, end - comma - 1);
    }
  }
  auto kindOf = [&](const ww::SoundFields &f) {
    auto it = speakers.find(f.source);
    std::string speaker = it == speakers.end() ? "" : lowerAscii(it->second);
    return speaker == "player_m" ? kPlayerMaleMixer
           : speaker == "player_f" ? kPlayerFemaleMixer
                                   : kNpcMixer;
  };
  std::map<uint32_t, int> counts[3];
  for (const ww::HircObject &o : bank.objects) {
    if (o.type == ww::HircType::Sound) {
      UE3_TRY_ASSIGN(ww::SoundFields f, ww::readSound(o));
      counts[kindOf(f)][f.parent]++;
    }
  }
  Mixers out;
  for (int k = 0; k < 3; k++) {
    if (counts[k].empty()) {
      continue;
    }
    out.mixer[k] = std::max_element(counts[k].begin(), counts[k].end(), [](auto &a, auto &b) {
                     return a.second < b.second;
                   })->first;
    for (const ww::HircObject &o : bank.objects) {
      if (o.type == ww::HircType::Sound) {
        ww::SoundFields f = ww::readSound(o).value();
        if (f.parent == out.mixer[k] && kindOf(f) == k) {
          out.sample[k] = o;
          break;
        }
      }
    }
  }
  return out;
}

/** Each new line's object ids; the female source is the male's without a female recording. */
struct LineIds {
  uint32_t source[2] = {};
  uint32_t sound[2] = {}, action[2] = {}, event[2] = {};
};

LineIds lineIds(const ConversationSpec &spec, const LineAudio &l)
{
  LineIds ids;
  ids.source[0] = ww::id(streamName(spec, l.strRef, 'm'));
  ids.source[1] = l.female ? ww::id(streamName(spec, l.strRef, 'f')) : ids.source[0];
  const char genders[2] = {'m', 'f'};
  for (int g = 0; g < 2; g++) {
    std::string stem = audioBankName(spec) + "/" + std::to_string(l.strRef) + "_" + genders[g];
    ids.sound[g] = ww::id(stem + "/sound");
    ids.action[g] = ww::id(stem + "/action");
    ids.event[g] = ww::id(eventName(l.strRef, genders[g]));
  }
  return ids;
}

/** The bank for `lines`, from the template's. */
Result<ww::Bank> buildBank(const ww::Bank &tpl, const Mixers &mixers,
                           const ConversationSpec &spec, const std::vector<LineAudio> &lines)
{
  uint32_t bankId = ww::id(audioBankName(spec));
  std::set<uint32_t> removed, template_;
  for (const ww::HircObject &o : tpl.objects) {
    template_.insert(o.id);
    if (o.type == ww::HircType::Sound || o.type == ww::HircType::Action ||
        o.type == ww::HircType::Event) {
      removed.insert(o.id);
    }
  }
  ww::Bank out;
  out.chunks = tpl.chunks;
  out.setBankId(bankId);
  // Our sounds, by the mixer they go under.
  std::map<uint32_t, std::vector<ww::HircObject>> sounds;
  for (const LineAudio &l : lines) {
    LineIds ids = lineIds(spec, l);
    for (int g = 0; g < 2; g++) {
      int kind = mixerKind(l, g);
      if (!mixers.mixer[kind]) {
        return Error("node " + std::to_string(l.node) + ": the template's bank has no mixer " +
                     "for " + kMixerKinds[kind] + " lines to go under");
      }
      UE3_TRY_ASSIGN(ww::SoundFields f, ww::readSound(mixers.sample[kind]));
      f.plugin = l.of(g).info.plugin;
      f.source = ids.source[g];
      UE3_TRY_ASSIGN(ww::HircObject s, ww::withSound(mixers.sample[kind], f));
      s.id = ids.sound[g];
      sounds[mixers.mixer[kind]].push_back(std::move(s));
    }
  }
  // Children before their parents, as vanilla's banks have them.
  for (const ww::HircObject &o : tpl.objects) {
    if (removed.count(o.id)) {
      continue;
    }
    if (o.type != ww::HircType::ActorMixer) {
      out.objects.push_back(o);
      continue;
    }
    UE3_TRY_ASSIGN(ww::Children kids, ww::readChildren(o));
    std::vector<uint32_t> keep;
    for (uint32_t id : kids.ids) {
      if (!removed.count(id)) {
        keep.push_back(id);
      }
    }
    auto ours = sounds.find(o.id);
    if (ours != sounds.end()) {
      for (const ww::HircObject &s : ours->second) {
        out.objects.push_back(s);
        keep.push_back(s.id);
      }
      sounds.erase(ours);
    }
    UE3_TRY_ASSIGN(ww::HircObject m, ww::withChildren(o, keep));
    out.objects.push_back(std::move(m));
  }
  if (!sounds.empty()) {
    return Error("the template's sounds hang from " + std::to_string(sounds.begin()->first) +
                 ", which isn't an actor-mixer in its bank");
  }
  for (const LineAudio &l : lines) {
    LineIds ids = lineIds(spec, l);
    for (int g = 0; g < 2; g++) {
      out.objects.push_back(ww::playAction(ids.action[g], {ids.sound[g], bankId}));
      out.objects.push_back(ww::event(ids.event[g], {ids.action[g]}));
    }
  }
  // Every id once, and none of ours the template's: its bank may be loaded with ours.
  std::set<uint32_t> seen;
  for (const ww::HircObject &o : out.objects) {
    if (!seen.insert(o.id).second) {
      return Error("the bank would hold object id " + std::to_string(o.id) + " twice");
    }
  }
  for (const LineAudio &l : lines) {
    LineIds ids = lineIds(spec, l);
    for (uint32_t id : {ids.sound[0], ids.sound[1], ids.action[0], ids.action[1],
                        ids.event[0], ids.event[1]}) {
      if (template_.count(id)) {
        return Error("node " + std::to_string(l.node) + ": object id " + std::to_string(id) +
                     " is already in the template's bank");
      }
    }
  }
  return out;
}

/** A recording from `file`: a WAV written as a PCM WEM, or a WEM less its `hash` chunk. */
Result<Recording> readRecording(const std::filesystem::path &file, const std::string &what)
{
  UE3_TRY_ASSIGN(std::vector<uint8_t> bytes, readFile(file));
  std::string ext = lowerAscii(file.extension().string());
  Recording out;
  if (ext == ".wav") {
    auto pcm = ww::readWav(bytes);
    if (!pcm.ok()) {
      return Error(pcm.error().message()).within(what);
    }
    UE3_TRY_ASSIGN(out.wem, ww::pcmWem(pcm.value()));
  }
  else if (ext == ".wem") {
    UE3_TRY_ASSIGN(out.wem, ww::withoutHash(bytes));
  }
  else {
    return Error(what + "'s audio is neither a .wav nor a .wem");
  }
  auto info = ww::readWem(out.wem);
  if (!info.ok()) {
    return Error(info.error().message()).within(what);
  }
  out.info = info.value();
  return out;
}

/** The template conversation's bank, read, and its mixers. */
Result<std::pair<ww::Bank, Mixers>> readTemplate(const Package &tpl, Schemas &schemas,
                                                 const ConversationSpec &spec)
{
  ExportReader r(tpl, schemas);
  UE3_TRY_ASSIGN(ObjectIndex at, templateBank(tpl, spec));
  UE3_TRY_ASSIGN(std::span<const uint8_t> bytes, bankBytes(r, at));
  UE3_TRY_ASSIGN(ww::Bank bank, ww::readBank(bytes));
  UE3_TRY_ASSIGN(Mixers mixers, templateMixers(tpl, schemas, bank));
  return std::pair{std::move(bank), std::move(mixers)};
}

} // namespace

double LineAudio::seconds() const
{
  return std::max(male.info.seconds(), female ? female->info.seconds() : 0.0);
}

std::string audioBankName(const ConversationSpec &spec) { return spec.name + "_vo"; }

Result<std::vector<LineAudio>> readLineAudio(const ConversationSpec &spec,
                                             const ConversationProbe *probe,
                                             const std::filesystem::path &probeFolder)
{
  // Every string a node shows: the engine finds a line's event by its string id.
  std::map<int32_t, int> shown;
  for (const EntrySpec &e : spec.entries) {
    shown[e.silent ? 0 : e.text]++;
  }
  for (const ReplySpec &r : spec.replies) {
    shown[r.silent ? 0 : r.text]++;
  }
  std::vector<LineAudio> out;
  auto add = [&](int32_t node, int32_t text, bool silent, bool reply,
                 int32_t speaker) -> Status {
    const NodeProbe &n = probeOf(probe, node);
    if (silent || !n.audio) {
      return Status();
    }
    std::string what = "node " + std::to_string(node);
    if (shown[text] > 1) {
      return Error(what + " has audio, but another node shows its string " +
                   std::to_string(text) + ", and would play it too");
    }
    if (probe && probe->externalText.count(text)) {
      return Error(what + " has audio, but its string " + std::to_string(text) +
                   " is external: vanilla's line has events of that name");
    }
    LineAudio l;
    l.node = node;
    l.strRef = text;
    l.reply = reply;
    l.speaker = speaker;
    UE3_TRY_ASSIGN(l.male, readRecording(probeFolder / n.audio->male, what));
    if (n.audio->female) {
      UE3_TRY_ASSIGN(l.female, readRecording(probeFolder / *n.audio->female, what));
    }
    out.push_back(std::move(l));
    return Status();
  };
  for (const ReplySpec &r : spec.replies) {
    UE3_TRY(add(r.id, r.text, r.silent, true, kPlayerSpeaker));
  }
  for (const EntrySpec &e : spec.entries) {
    UE3_TRY(add(e.id, e.text, e.silent, false, e.speaker));
  }
  // Vanilla's order: by speaker index, so Shepard's lines first.
  std::stable_sort(out.begin(), out.end(), [](const LineAudio &a, const LineAudio &b) {
    return a.speaker < b.speaker;
  });
  if (probe && probe->reverseSoundObjects) {
    std::reverse(out.begin(), out.end());
  }
  return out;
}

ConversationSpec withAudioLengths(const ConversationSpec &spec,
                                  const std::vector<LineAudio> &lines)
{
  ConversationSpec out = spec;
  for (const LineAudio &l : lines) {
    float seconds = float(l.seconds() + kAudioTail);
    for (EntrySpec &e : out.entries) {
      e.seconds = e.id == l.node && !l.reply ? seconds : e.seconds;
    }
    for (ReplySpec &r : out.replies) {
      r.seconds = r.id == l.node && l.reply ? seconds : r.seconds;
    }
  }
  return out;
}

ConversationProbe withAudioProbe(const ConversationProbe *probe,
                                 const std::vector<LineAudio> &lines)
{
  ConversationProbe out = probe ? *probe : ConversationProbe{};
  for (const LineAudio &l : lines) {
    if (!l.reply) {
      NodeProbe &n = out.nodes[l.node];
      n.nonTextLine = n.nonTextLine.value_or(false);
    }
  }
  return out;
}

Result<std::vector<std::pair<ObjectIndex, ObjectIndex>>>
writeAudio(kismet::KismetBuilder &k, const ConversationSpec &spec,
           const ConversationAudio &audio, const Package &templatePackage, ObjectIndex pkg)
{
  PackageBuilder &b = k.package();
  std::vector<std::pair<ObjectIndex, ObjectIndex>> out(audio.lines.size());
  if (audio.lines.empty()) {
    return out;
  }
  UE3_TRY_ASSIGN(auto tplAndMixers, readTemplate(templatePackage, k.schemas(), spec));
  UE3_TRY_ASSIGN(ww::Bank bank,
                 buildBank(tplAndMixers.first, tplAndMixers.second, spec, audio.lines));

  UE3_TRY_ASSIGN(ObjectIndex packageClass, k.ensureClass("Package", "Core"));
  UE3_TRY_ASSIGN(ObjectIndex bankClass, k.ensureClass("WwiseBank", "WwiseAudio"));
  UE3_TRY_ASSIGN(ObjectIndex streamClass, k.ensureClass("WwiseStream", "WwiseAudio"));
  UE3_TRY_ASSIGN(ObjectIndex eventClass, k.ensureClass("WwiseEvent", "WwiseAudio"));
  UE3_TRY_ASSIGN(ObjectIndex init,
                 k.importPath("SFXWwise_Init.Init", "WwiseBank", "WwiseAudio"));

  ObjectIndex audioPkg =
      k.createExport(b.exactName("Audio"), packageClass, pkg, kAudioPackageFlags, {});
  std::string bankName = audioBankName(spec);
  ObjectIndex bankAt = k.createExport(b.exactName(bankName), bankClass, audioPkg, kBankFlags,
                                      {prop("Parent", objectValue(init)),
                                       prop("IsLocalised", boolValue(true)),
                                       prop("Id", intValue(int32_t(ww::id(bankName))))});
  std::vector<uint8_t> bnk = ww::writeBank(bank);
  UE3_TRY(b.setBinary(bankAt, bulk(0, bnk, uint32_t(bnk.size()), 0)));

  std::vector<ObjectIndex> streams;
  for (const LineAudio &l : audio.lines) {
    for (int g = 0; g < (l.female ? 2 : 1); g++) {
      const Recording &rec = l.of(g);
      std::string name = streamName(spec, l.strRef, g ? 'f' : 'm');
      ObjectIndex s = k.createExport(b.exactName(name), streamClass, audioPkg, kStreamFlags,
                                     {prop("Filename", nameValue(b.nameRef(audio.afc))),
                                      prop("Id", intValue(int32_t(ww::id(name))))});
      UE3_TRY(b.setBinary(s, bulk(kBulkInOtherFile, {}, uint32_t(rec.wem.size()), rec.offset)));
      streams.push_back(s);
    }
  }
  ByteWriter list;
  list.i32(int32_t(streams.size()));
  for (ObjectIndex s : streams) {
    list.i32(s);
  }
  for (size_t i = 0; i < audio.lines.size(); i++) {
    const LineAudio &l = audio.lines[i];
    ObjectIndex ev[2];
    const char genders[2] = {'m', 'f'};
    for (int g = 0; g < 2; g++) {
      std::string name = eventName(l.strRef, genders[g]);
      ev[g] = k.createExport(
          b.exactName(name), eventClass, audioPkg, kBankFlags,
          {prop("Relationships", structValue("WwiseRelationships",
                                             {prop("Bank", objectValue(bankAt))})),
           prop("Id", intValue(int32_t(ww::id(name)))),
           prop("DurationSeconds", floatValue(float(l.of(g).info.seconds()))),
           prop("IsLocalised", boolValue(true))});
      UE3_TRY(b.setBinary(ev[g], list.data()));
    }
    out[i] = {ev[0], ev[1]};
  }
  return out;
}

Result<std::vector<std::string>> checkAudio(const ConversationSpec &spec,
                                            const ConversationAudio &audio,
                                            const Package &level,
                                            const Package &templatePackage, Schemas &schemas,
                                            const std::vector<uint8_t> &afc)
{
  std::vector<std::string> problems;
  if (audio.empty()) {
    return problems;
  }
  UE3_TRY_ASSIGN(auto tplAndMixers, readTemplate(templatePackage, schemas, spec));
  const Mixers &mixers = tplAndMixers.second;
  auto expect = [&](bool ok, const std::string &what) {
    if (!ok) {
      problems.push_back(what);
    }
  };
  ExportReader r(level, schemas);
  ObjectIndex conv = exportAt(level, spec.package + "." + spec.name, "BioConversation");
  if (!conv) {
    return Error("no conversation " + spec.package + "." + spec.name);
  }
  UE3_TRY_ASSIGN(const std::vector<Property> *cp, r.props(conv));
  for (const char *faces : {"m_aMaleFaceSets", "m_aFemaleFaceSets", "m_pNonSpeakerFaceFXSet"}) {
    expect(!find(*cp, faces), std::string("the conversation has ") + faces);
  }
  const Property *male = find(*cp, "m_aMaleSoundObjects");
  const Property *female = find(*cp, "m_aFemaleSoundObjects");
  bool lists = male && female && male->value.items.size() == audio.lines.size() &&
               female->value.items.size() == audio.lines.size();
  expect(lists, "the sound objects: one per line with audio");
  if (!lists) {
    return problems;
  }

  ObjectIndex bankAt = exportAt(level, spec.package + ".Audio." + audioBankName(spec),
                                "WwiseBank");
  std::optional<ww::Bank> bank;
  if (bankAt) {
    auto bytes = bankBytes(r, bankAt);
    if (bytes.ok()) {
      auto read = ww::readBank(bytes.value());
      if (read.ok()) {
        bank = std::move(read).value();
      }
    }
    expect(bool(bank), "the bank can't be read back");
    expect(!bank || bank->bankId() == ww::id(audioBankName(spec)), "the bank's id in BKHD");
    const Property *id = r.find(bankAt, "Id");
    expect(id && uint32_t(id->value.i) == ww::id(audioBankName(spec)), "the bank's Id");
  }
  std::map<uint32_t, const ww::HircObject *> objects;
  if (bank) {
    for (const ww::HircObject &o : bank->objects) {
      objects[o.id] = &o;
    }
  }

  for (size_t i = 0; i < audio.lines.size(); i++) {
    const LineAudio &l = audio.lines[i];
    std::string what = "node " + std::to_string(l.node) + "'s audio";
    for (int g = 0; g < 2; g++) {
      std::string gw = what + (g ? " (female)" : " (male)");
      ObjectIndex ev = (g ? female : male)->value.items[i].i;
      std::string name = eventName(l.strRef, g ? 'f' : 'm');
      expect(ev > 0 && level.objectPath(ev) == spec.package + ".Audio." + name,
             gw + ": the event isn't " + name);
      if (ev <= 0 || !bank) {
        expect(bool(bank), gw + ": no bank");
        continue;
      }
      const Property *id = r.find(ev, "Id");
      expect(id && uint32_t(id->value.i) == ww::id(name), gw + ": the event's Id");
      const Property *rel = r.find(ev, "Relationships");
      const Property *relBank = rel ? find(rel->value.props, "Bank") : nullptr;
      expect(relBank && relBank->value.i == bankAt, gw + ": the event's bank");
      const Recording &rec = l.of(g);
      const Property *d = r.find(ev, "DurationSeconds");
      expect(d && std::abs(d->value.f - rec.info.seconds()) < 1e-3,
             gw + ": the event's length");

      // The event's streams, then the chain through the bank to this line's.
      UE3_TRY_ASSIGN(std::span<const uint8_t> evBin, r.binary(ev));
      ByteReader er(evBin);
      std::vector<ObjectIndex> streams(size_t(std::max(0, er.i32())));
      for (ObjectIndex &s : streams) {
        s = er.i32();
      }
      expect(!er.failed() && er.pos() == evBin.size(), gw + ": the event's stream list");
      auto obj = objects.find(ww::id(name));
      std::vector<uint32_t> acts;
      if (obj != objects.end()) {
        auto read = ww::readEvent(*obj->second);
        acts = read.ok() ? read.value() : acts;
      }
      if (acts.size() != 1 || !objects.count(acts[0])) {
        problems.push_back(gw + ": the bank has no event with one action for it");
        continue;
      }
      auto act = ww::readPlayAction(*objects[acts[0]]);
      expect(act.ok() && act.value().bank == ww::id(audioBankName(spec)),
             gw + ": the action's bank");
      if (!act.ok() || !objects.count(act.value().target) ||
          !ww::readSound(*objects[act.value().target]).ok()) {
        problems.push_back(gw + ": the action plays no sound");
        continue;
      }
      ww::SoundFields snd = ww::readSound(*objects[act.value().target]).value();
      expect(snd.plugin == rec.info.plugin, gw + ": the sound's codec");
      // Under the mixer for its kind of line, which lists it.
      uint32_t mixer = mixers.mixer[mixerKind(l, g)];
      auto parent = objects.find(snd.parent);
      bool listed = false;
      if (parent != objects.end() && parent->second->type == ww::HircType::ActorMixer) {
        auto kids = ww::readChildren(*parent->second);
        listed = kids.ok() && std::count(kids.value().ids.begin(), kids.value().ids.end(),
                                         act.value().target) == 1;
      }
      expect(mixer && snd.parent == mixer && listed,
             gw + ": the sound isn't a child of the " + kMixerKinds[mixerKind(l, g)] +
                 " mixer");
      ObjectIndex stream = 0;
      for (ObjectIndex s : streams) {
        const Property *sid = s > 0 ? r.find(s, "Id") : nullptr;
        stream = sid && uint32_t(sid->value.i) == snd.source ? s : stream;
      }
      if (!stream) {
        problems.push_back(gw + ": no listed stream is the sound's source");
        continue;
      }
      const Property *file = r.find(stream, "Filename");
      expect(file && level.nameText(file->value.name) == audio.afc,
             gw + ": the stream's file");
      UE3_TRY_ASSIGN(std::span<const uint8_t> sBin, r.binary(stream));
      ByteReader sr(sBin);
      uint32_t flags = sr.u32(), size = sr.u32(), size2 = sr.u32(), offset = sr.u32();
      bool bytes = !sr.failed() && flags == kBulkInOtherFile && size == size2 &&
                   size_t(offset) + size <= afc.size() && size == rec.wem.size() &&
                   std::equal(rec.wem.begin(), rec.wem.end(), afc.begin() + offset);
      expect(bytes, gw + ": the stream's bytes in the AFC aren't the line's");
    }
  }
  return problems;
}

} // namespace melevel::app
