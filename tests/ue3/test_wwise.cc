// Wwise's files with no game files: ids against values read from engineering's banks, a PCM
// WEM written and read back, and a bank assembled from vanilla's object bodies, read and
// written back.

#include "ue3/wwise.h"
#include "ue3/writer.h"

#include "test_util.h"

#include <string>
#include <vector>

test_init;

using namespace ue3;
using namespace ue3::wwise;

namespace {

std::vector<uint8_t> fromHex(std::string_view h)
{
  std::vector<uint8_t> out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) {
    out.push_back(uint8_t(std::stoi(std::string(h.substr(i, 2)), nullptr, 16)));
  }
  return out;
}

/** A WAV of `n` mono 16-bit samples at 22,050 Hz, counting up. */
std::vector<uint8_t> wav(size_t n, uint16_t format = 1, uint16_t channels = 1)
{
  ByteWriter w;
  w.bytes(fromHex("52494646")); // RIFF
  w.u32(uint32_t(36 + n * 2));
  w.bytes(fromHex("57415645666d7420")); // WAVEfmt
  w.u32(16);
  w.u16(format);
  w.u16(channels);
  w.u32(22050);
  w.u32(44100);
  w.u16(2);
  w.u16(16);
  w.bytes(fromHex("64617461")); // data
  w.u32(uint32_t(n * 2));
  for (size_t i = 0; i < n; i++) {
    w.u16(uint16_t(i));
  }
  return std::move(w).take();
}

// Tali's bank in engineering: a sound and its Play action (bodies as read from
// norhen_tali_ambs_a).
const char *kSound = "0100040002cdbceb08a90700000100000000000000cbb12611000100000040c1"
                     "00000000000000000000000000";
const char *kAction = "0304dbd9192e000000041a4d2c68";

} // namespace

int main()
{
  // Ids, each checked against engineering's packages.
  test_assert(id("VO_631480_m_Play") == 1427258158u);
  test_assert(id("norhen_tali_ambs_a") == 1747733786u);
  test_assert(id("English(US)") == 0x28ccf006u);
  test_assert(id("ENGLISH(us)") == id("english(us)"));

  // WAV → PCM WEM → header.
  {
    auto pcm = readWav(wav(1000));
    test_assert(pcm.ok() && pcm.value().channels == 1 && pcm.value().rate == 22050);
    test_assert(pcm.value().samples.size() == 1000 && pcm.value().samples[999] == 999);
    auto wem = pcmWem(pcm.value());
    test_assert(wem.ok());
    auto info = readWem(wem.value());
    test_assert(info.ok() && info.value().plugin == kPcm && info.value().samples == 1000);
    test_assert(info.value().seconds() > 0.045 && info.value().seconds() < 0.046);
    // The samples start on a 16-byte boundary, and the RIFF size covers the file.
    const std::vector<uint8_t> &b = wem.value();
    size_t data = 0;
    for (size_t i = 12; i + 4 <= b.size(); i++) {
      if (b[i] == 'd' && b[i + 1] == 'a' && b[i + 2] == 't' && b[i + 3] == 'a') {
        data = i + 8;
        break;
      }
    }
    test_assert(data % 16 == 0 && b[data + 2] == 1);
    test_assert(size_t(b[4] | b[5] << 8 | b[6] << 16) == b.size() - 8);
    // Nothing to strip.
    auto stripped = withoutHash(b);
    test_assert(stripped.ok() && stripped.value() == b);
  }
  test_assert(!readWav(wav(10, 3)).ok()); // float samples
  test_assert(!pcmWem(readWav(wav(10, 1, 2)).value()).ok()); // stereo
  test_assert(!readWav(fromHex("00112233")).ok());

  // A Vorbis header's sample count, and a hash chunk stripped (Wwise 2026's layout).
  {
    ByteWriter w;
    w.bytes(fromHex("52494646"));
    w.u32(0);
    w.bytes(fromHex("57415645666d7420"));
    w.u32(0x42);
    w.u16(0xFFFF);
    w.u16(1);
    w.u32(44100);
    w.u32(0);
    w.u16(0);
    w.u16(0);
    w.u16(0x30);
    w.u16(0);
    w.u32(0x4101);
    w.u32(88200); // the sample count
    for (int i = 0; i < 0x42 - 0x1C; i++) {
      w.u8(0);
    }
    w.bytes(fromHex("68617368")); // hash
    w.u32(16);
    for (int i = 0; i < 16; i++) {
      w.u8(0xAB);
    }
    w.bytes(fromHex("64617461"));
    w.u32(4);
    w.u32(0x01020304);
    std::vector<uint8_t> b = std::move(w).take();
    auto info = readWem(b);
    test_assert(info.ok() && info.value().plugin == kVorbis && info.value().seconds() == 2.0);
    auto stripped = withoutHash(b);
    test_assert(stripped.ok() && stripped.value().size() == b.size() - 24);
    auto again = readWem(stripped.value());
    test_assert(again.ok() && again.value().samples == 88200);
  }

  // Bank objects from vanilla's bodies.
  HircObject sound{HircType::Sound, 5614531, fromHex(kSound)};
  auto sf = readSound(sound);
  test_assert(sf.ok() && sf.value().plugin == kVorbis && sf.value().streamType == 2);
  test_assert(sf.value().source == 0x08ebbccd && sf.value().inMemorySize == 0x7a9);
  test_assert(sf.value().sourceBits == 1 && sf.value().parent == 287748555u);
  SoundFields changed = sf.value();
  changed.plugin = kPcm;
  changed.source = 42;
  changed.parent = 7;
  auto rewritten = withSound(sound, changed);
  test_assert(rewritten.ok() && readSound(rewritten.value()).value().source == 42);
  test_assert(readSound(rewritten.value()).value().parent == 7);

  HircObject action{HircType::Action, 1, fromHex(kAction)};
  auto af = readPlayAction(action);
  test_assert(af.ok() && af.value().target == 0x2e19d9db && af.value().bank == 0x682c4d1a);
  test_assert(playAction(1, af.value()).body == action.body);

  HircObject ev = event(1427258158u, {10596812u});
  auto actions = readEvent(ev);
  std::vector<uint32_t> one = {10596812u};
  test_assert(actions.ok() && actions.value() == one);

  // A mixer: some parameters, then one child.
  HircObject mixer{HircType::ActorMixer, 9, fromHex("01010000000000000001000000")};
  mixer.body.insert(mixer.body.end(), {1, 0, 0, 0, 0xc3, 0xab, 0x55, 0x00});
  auto kids = readChildren(mixer);
  std::vector<uint32_t> child = {0x0055abc3u};
  test_assert(kids.ok() && kids.value().ids == child);
  auto two = withChildren(mixer, {5, 6});
  std::vector<uint32_t> fiveSix = {5, 6};
  test_assert(two.ok() && readChildren(two.value()).value().ids == fiveSix);

  // A bank: BKHD, then HIRC, read and written back exactly.
  Bank bank;
  bank.chunks.push_back({"BKHD", fromHex("86000000e7751dd506f0cc2800000000941d000000000000")});
  bank.objects = {sound, mixer, action, ev};
  std::vector<uint8_t> bytes = writeBank(bank);
  auto back = readBank(bytes);
  test_assert(back.ok() && back.value().objects.size() == 4);
  test_assert(writeBank(back.value()) == bytes);
  test_assert(back.value().language() == 0x28ccf006u);
  back.value().setBankId(77);
  test_assert(back.value().bankId() == 77);
  std::vector<uint8_t> v2 = bytes;
  v2[8] = 0x87; // version 135
  test_assert(!readBank(v2).ok());

  return test_end();
}
