// The start of a Level's binary: reading Self and Actors, and appending actors, on bytes
// shaped like engineering's (Self, a count, the actors, then the rest of the binary).

#include "ue3/level.h"
#include "ue3/writer.h"

#include "test_util.h"

#include <vector>

test_init;

using namespace ue3;

namespace {

std::vector<uint8_t> binary(std::vector<int32_t> actors)
{
  ByteWriter w;
  w.i32(430); // Self
  w.i32(int32_t(actors.size()));
  for (int32_t a : actors) {
    w.i32(a);
  }
  for (int b : {0xDE, 0xAD, 0xBE, 0xEF}) { // the URL and the rest, untouched
    w.u8(uint8_t(b));
  }
  return std::move(w).take();
}

void testRead()
{
  auto level = readLevelActors(binary({431, 0, 919}));
  test_assert(level.ok());
  if (level.ok()) {
    test_assert(level.value().self == 430 &&
                (level.value().actors == std::vector<ObjectIndex>{431, 0, 919}));
  }
  std::vector<uint8_t> b = binary({431});
  b[4] = 200; // a count past the end
  test_assert(!readLevelActors(b).ok());
  b[4] = 0xFF, b[5] = 0xFF, b[6] = 0xFF, b[7] = 0xFF; // negative
  test_assert(!readLevelActors(b).ok());
  test_assert(!readLevelActors(std::vector<uint8_t>(6)).ok());
}

void testAppend()
{
  std::vector<uint8_t> b = binary({431, 0, 919});
  std::vector<ObjectIndex> added{1080, 1082};
  test_assert(appendLevelActors(b, added).ok());
  test_assert(b == binary({431, 0, 919, 1080, 1082}));
  // An actor already listed, given twice, or not an export.
  for (std::vector<ObjectIndex> bad : {std::vector<ObjectIndex>{919},
                                       std::vector<ObjectIndex>{2000, 2000},
                                       std::vector<ObjectIndex>{0},
                                       std::vector<ObjectIndex>{-5}}) {
    std::vector<uint8_t> c = binary({431, 0, 919});
    test_assert(!appendLevelActors(c, bad).ok() && c == binary({431, 0, 919}));
  }
  std::vector<uint8_t> none = binary({431});
  test_assert(appendLevelActors(none, {}).ok() && none == binary({431}));
}

} // namespace

int main()
{
  testRead();
  testAppend();
  return test_end();
}
