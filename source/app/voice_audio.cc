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

std::string streamName(const ConversationSpec &spec, int32_t strRef)
{
  return spec.name + "_" + std::to_string(strRef) + "_wav";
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

/** The mixer most of a bank's sounds hang from, and one of its sounds. */
Result<std::pair<uint32_t, ww::HircObject>> lineMixer(const ww::Bank &bank)
{
  std::map<uint32_t, int> parents;
  for (const ww::HircObject &o : bank.objects) {
    if (o.type == ww::HircType::Sound) {
      UE3_TRY_ASSIGN(ww::SoundFields f, ww::readSound(o));
      parents[f.parent]++;
    }
  }
  if (parents.empty()) {
    return Error("the template's bank has no sounds");
  }
  uint32_t mixer = std::max_element(parents.begin(), parents.end(), [](auto &a, auto &b) {
                     return a.second < b.second;
                   })->first;
  for (const ww::HircObject &o : bank.objects) {
    if (o.type == ww::HircType::Sound && ww::readSound(o).value().parent == mixer) {
      return std::pair{mixer, o};
    }
  }
  return Error("unreachable");
}

/** Each new line's object ids. */
struct LineIds {
  uint32_t source = 0;
  uint32_t sound[2] = {}, action[2] = {}, event[2] = {};
};

LineIds lineIds(const ConversationSpec &spec, const LineAudio &l)
{
  LineIds ids;
  ids.source = ww::id(streamName(spec, l.strRef));
  const char genders[2] = {'m', 'f'};
  for (int g = 0; g < 2; g++) {
    std::string stem = audioBankName(spec) + "/" + std::to_string(l.strRef) + "_" + genders[g];
    ids.sound[g] = ww::id(stem + "/sound");
    ids.action[g] = ww::id(stem + "/action");
    ids.event[g] = ww::id(eventName(l.strRef, genders[g]));
  }
  return ids;
}

/** The bank for `lines` (each with new audio), from the template's. */
Result<ww::Bank> buildBank(const ww::Bank &tpl, const ConversationSpec &spec,
                           const std::vector<const LineAudio *> &lines)
{
  UE3_TRY_ASSIGN(auto mixerAndSound, lineMixer(tpl));
  auto [mixer, sampleSound] = mixerAndSound;
  UE3_TRY_ASSIGN(ww::SoundFields sample, ww::readSound(sampleSound));
  uint32_t bankId = ww::id(audioBankName(spec));

  std::set<uint32_t> removed;
  for (const ww::HircObject &o : tpl.objects) {
    if (o.type == ww::HircType::Sound || o.type == ww::HircType::Action ||
        o.type == ww::HircType::Event) {
      removed.insert(o.id);
    }
  }
  ww::Bank out;
  out.chunks = tpl.chunks;
  out.setBankId(bankId);
  std::vector<uint32_t> ours;
  std::vector<ww::HircObject> sounds;
  for (const LineAudio *l : lines) {
    LineIds ids = lineIds(spec, *l);
    for (int g = 0; g < 2; g++) {
      ww::SoundFields f = sample;
      f.plugin = l->info.plugin;
      f.source = ids.source;
      UE3_TRY_ASSIGN(ww::HircObject s, ww::withSound(sampleSound, f));
      s.id = ids.sound[g];
      sounds.push_back(std::move(s));
      ours.push_back(ids.sound[g]);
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
    if (o.id == mixer) {
      out.objects.insert(out.objects.end(), sounds.begin(), sounds.end());
      keep.insert(keep.end(), ours.begin(), ours.end());
    }
    UE3_TRY_ASSIGN(ww::HircObject m, ww::withChildren(o, keep));
    out.objects.push_back(std::move(m));
  }
  for (const LineAudio *l : lines) {
    LineIds ids = lineIds(spec, *l);
    for (int g = 0; g < 2; g++) {
      out.objects.push_back(ww::playAction(ids.action[g], {ids.sound[g], bankId}));
      out.objects.push_back(ww::event(ids.event[g], {ids.action[g]}));
    }
  }
  // Every id once: ours mustn't meet the template's.
  std::set<uint32_t> seen;
  for (const ww::HircObject &o : out.objects) {
    if (!seen.insert(o.id).second) {
      return Error("the bank would hold object id " + std::to_string(o.id) + " twice");
    }
  }
  return out;
}

} // namespace

std::string audioBankName(const ConversationSpec &spec) { return spec.name + "_vo"; }

Result<std::vector<LineAudio>> readLineAudio(const ConversationSpec &spec,
                                             const ConversationProbe *probe,
                                             const std::filesystem::path &probeFolder,
                                             const Package &templatePackage, Schemas &schemas)
{
  std::vector<LineAudio> out;
  std::set<int32_t> strRefs;
  ExportReader r(templatePackage, schemas);
  for (const EntrySpec &e : spec.entries) {
    const NodeProbe &n = probeOf(probe, e.id);
    if (e.silent || (!n.audio && n.soundEvents.empty())) {
      continue;
    }
    LineAudio l;
    l.node = e.id;
    l.strRef = e.text;
    std::string what = "node " + std::to_string(e.id);
    if (n.audio) {
      std::filesystem::path file = probeFolder / std::filesystem::path(*n.audio);
      UE3_TRY_ASSIGN(std::vector<uint8_t> bytes, readFile(file));
      std::string ext = lowerAscii(file.extension().string());
      if (ext == ".wav") {
        auto pcm = ww::readWav(bytes);
        if (!pcm.ok()) {
          return Error(pcm.error().message()).within(what);
        }
        UE3_TRY_ASSIGN(l.wem, ww::pcmWem(pcm.value()));
      }
      else if (ext == ".wem") {
        UE3_TRY_ASSIGN(l.wem, ww::withoutHash(bytes));
      }
      else {
        return Error(what + "'s audio is neither a .wav nor a .wem");
      }
      auto info = ww::readWem(l.wem);
      if (!info.ok()) {
        return Error(info.error().message()).within(what);
      }
      l.info = info.value();
      l.seconds = l.info.seconds();
      if (!strRefs.insert(e.text).second) {
        return Error(what + " shows string " + std::to_string(e.text) +
                     " as another line with audio does; each needs its own events");
      }
    }
    else {
      l.events = n.soundEvents;
      for (const std::string &path : l.events) {
        ObjectIndex ev = exportAt(templatePackage, path, "WwiseEvent");
        const Property *d = ev ? r.find(ev, "DurationSeconds") : nullptr;
        if (!d) {
          return Error(what + ": the template package has no event " + path +
                       " with a length");
        }
        l.seconds = std::max(l.seconds, double(d->value.f));
      }
    }
    out.push_back(std::move(l));
  }
  return out;
}

ConversationSpec withAudioLengths(const ConversationSpec &spec,
                                  const std::vector<LineAudio> &lines)
{
  ConversationSpec out = spec;
  for (const LineAudio &l : lines) {
    for (EntrySpec &e : out.entries) {
      if (e.id == l.node) {
        e.seconds = float(l.seconds + kAudioTail);
      }
    }
  }
  return out;
}

ConversationProbe withAudioProbe(const ConversationProbe *probe,
                                 const std::vector<LineAudio> &lines)
{
  ConversationProbe out = probe ? *probe : ConversationProbe{};
  for (const LineAudio &l : lines) {
    NodeProbe &n = out.nodes[l.node];
    n.nonTextLine = n.nonTextLine.value_or(false);
  }
  return out;
}

Result<std::vector<std::pair<ObjectIndex, ObjectIndex>>>
writeAudio(kismet::KismetBuilder &k, const ConversationSpec &spec,
           const ConversationAudio &audio, const Package &templatePackage, ObjectIndex pkg)
{
  PackageBuilder &b = k.package();
  std::vector<std::pair<ObjectIndex, ObjectIndex>> out(audio.lines.size());
  std::vector<const LineAudio *> fresh;
  for (size_t i = 0; i < audio.lines.size(); i++) {
    const LineAudio &l = audio.lines[i];
    if (l.events.empty()) {
      fresh.push_back(&l);
      continue;
    }
    UE3_TRY_ASSIGN(out[i].first, k.importPath(l.events[0], "WwiseEvent", "WwiseAudio"));
    UE3_TRY_ASSIGN(out[i].second, k.importPath(l.events[1], "WwiseEvent", "WwiseAudio"));
  }
  if (fresh.empty()) {
    return out;
  }

  ExportReader r(templatePackage, k.schemas());
  UE3_TRY_ASSIGN(ObjectIndex tplBank, templateBank(templatePackage, spec));
  UE3_TRY_ASSIGN(std::span<const uint8_t> tplBytes, bankBytes(r, tplBank));
  UE3_TRY_ASSIGN(ww::Bank tpl, ww::readBank(tplBytes));
  UE3_TRY_ASSIGN(ww::Bank bank, buildBank(tpl, spec, fresh));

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
  for (const LineAudio *l : fresh) {
    std::string name = streamName(spec, l->strRef);
    ObjectIndex s = k.createExport(b.exactName(name), streamClass, audioPkg, kStreamFlags,
                                   {prop("Filename", nameValue(b.nameRef(audio.afc))),
                                    prop("Id", intValue(int32_t(ww::id(name))))});
    UE3_TRY(b.setBinary(s, bulk(kBulkInOtherFile, {}, uint32_t(l->wem.size()), l->offset)));
    streams.push_back(s);
  }
  ByteWriter list;
  list.i32(int32_t(streams.size()));
  for (ObjectIndex s : streams) {
    list.i32(s);
  }
  for (size_t i = 0; i < audio.lines.size(); i++) {
    const LineAudio &l = audio.lines[i];
    if (!l.events.empty()) {
      continue;
    }
    ObjectIndex ev[2];
    const char genders[2] = {'m', 'f'};
    for (int g = 0; g < 2; g++) {
      std::string name = eventName(l.strRef, genders[g]);
      ev[g] = k.createExport(
          b.exactName(name), eventClass, audioPkg, kBankFlags,
          {prop("Relationships", structValue("WwiseRelationships",
                                             {prop("Bank", objectValue(bankAt))})),
           prop("Id", intValue(int32_t(ww::id(name)))),
           prop("DurationSeconds", floatValue(float(l.seconds))),
           prop("IsLocalised", boolValue(true))});
      UE3_TRY(b.setBinary(ev[g], list.data()));
    }
    out[i] = {ev[0], ev[1]};
  }
  return out;
}

Result<std::vector<std::string>> checkAudio(const ConversationSpec &spec,
                                            const ConversationAudio &audio,
                                            const Package &level, Schemas &schemas,
                                            const std::vector<uint8_t> &afc)
{
  std::vector<std::string> problems;
  if (audio.empty()) {
    return problems;
  }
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
      if (!l.events.empty()) {
        expect(ev < 0 && lowerAscii(level.objectPath(ev)) == lowerAscii(l.events[size_t(g)]),
               gw + ": not the vanilla event given");
        continue;
      }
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
      const Property *d = r.find(ev, "DurationSeconds");
      expect(d && std::abs(d->value.f - l.seconds) < 1e-3, gw + ": the event's length");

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
      expect(snd.plugin == l.info.plugin, gw + ": the sound's codec");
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
                   size_t(offset) + size <= afc.size() && size == l.wem.size() &&
                   std::equal(l.wem.begin(), l.wem.end(), afc.begin() + offset);
      expect(bytes, gw + ": the stream's bytes in the AFC aren't the line's");
    }
  }
  return problems;
}

} // namespace melevel::app
