// The default camera for voice lines, with no game files: reading camera names, and the
// choice on the cameras and vanilla counts of engineering's two stages (Tali's and Adams's,
// from the scan of 2026-11-30), then each fallback.

#include "app/voice_camera.h"

#include "test_util.h"

#include <string>

test_init;

using melevel::app::CameraCandidates;
using melevel::app::CameraChoice;
using melevel::app::chooseCamera;
using melevel::app::readCameraName;

namespace {

bool chose(const CameraChoice &c, const std::string &camera, const std::string &reason)
{
  return c.camera == camera && c.reason == reason;
}

void testNames()
{
  auto n = readCameraName("cam2_1_0");
  test_assert(n && n->framed == 2 && n->past == 1 && n->variant == "0");
  n = readCameraName("Cam12_0_31");
  test_assert(n && n->framed == 12 && n->past == 0 && n->variant == "31");
  n = readCameraName("cam2_1_2b");
  test_assert(n && n->variant == "2b");
  for (const char *bad : {"cam_screen", "Cam_1_2_1", "cam1_2", "cam1_2_", "camera1_2_3",
                          "cam1x2_3", ""}) {
    test_assert(!readCameraName(bad));
  }
}

const std::vector<std::string> kTaliStage{"cam3_0_4", "Cam4_0_6", "cam2_1_0", "Cam2_0_3"};
const std::vector<std::string> kAdamsStage{
    "cam1_2_4", "cam1_2_3", "cam1_2_2", "cam1_2_1", "cam2_1_4", "cam2_1_3", "cam2_1_2",
    "cam2_1_1", "Cam3_4_3", "Cam4_3_3", "Cam4_3_2", "Cam3_4_5", "Cam3_4_2", "cam5_6_2"};

void testVanilla()
{
  // Tali binds Tali to Node3 and Shepard to Node4. Vanilla never uses Cam4_0_6, which
  // frames Node4, so a voice to Shepard takes what vanilla shows on his replies.
  CameraCandidates toShepard{kTaliStage, {{"cam2_1_0", 5}, {"Cam2_0_3", 3}}, 4, 3};
  CameraChoice c = chooseCamera(toShepard);
  test_assert(chose(c, "cam2_1_0", "vanilla") && c.uses == 5);
  // To Tali: of Tali's lines' cameras, the one named for her node, though used less.
  CameraCandidates toTali{kTaliStage, {{"cam2_1_0", 9}, {"Cam2_0_3", 8}, {"cam3_0_4", 4}},
                          3, 4};
  test_assert(chose(chooseCamera(toTali), "cam3_0_4", "vanilla"));
  // Adams binds Shepard to Node1 and Adams to Node2.
  CameraCandidates adamsToShepard{
      kAdamsStage, {{"Cam3_4_5", 2}, {"Cam4_3_3", 1}, {"cam1_2_3", 1}, {"cam2_1_4", 1}}, 1, 2};
  test_assert(chose(chooseCamera(adamsToShepard), "cam1_2_3", "vanilla"));
  CameraCandidates toAdams{kAdamsStage, {{"cam2_1_3", 8}, {"cam2_1_2", 5}, {"cam1_2_3", 2}},
                           2, 1};
  test_assert(chose(chooseCamera(toAdams), "cam2_1_3", "vanilla"));
  // Ties go to the first by name; with no node known, every camera counts.
  CameraCandidates tie{kAdamsStage, {{"cam2_1_4", 2}, {"cam1_2_3", 2}}, std::nullopt, 1};
  test_assert(chose(chooseCamera(tie), "cam1_2_3", "vanilla"));
}

void testByName()
{
  // No vanilla shots: the listener's node, past the other principal's, lowest variant.
  test_assert(chose(chooseCamera({kAdamsStage, {}, 1, 2}), "cam1_2_1", "name"));
  // A listener on no node: the other principal's.
  test_assert(chose(chooseCamera({kAdamsStage, {}, std::nullopt, 2}), "cam2_1_1", "name"));
  test_assert(chose(chooseCamera({kAdamsStage, {}, 7, 2}), "cam2_1_1", "name"));
  // Past the other node first, then past none, then past any.
  std::vector<std::string> pasts{"cam1_0_1", "cam1_3_1", "cam1_2_5"};
  test_assert(chose(chooseCamera({pasts, {}, 1, 2}), "cam1_2_5", "name"));
  test_assert(chose(chooseCamera({{"cam1_0_1", "cam1_3_1"}, {}, 1, 2}), "cam1_0_1", "name"));
  test_assert(chose(chooseCamera({{"cam1_3_1"}, {}, 1, 2}), "cam1_3_1", "name"));
  // Numeric variants in order, then the rest by name.
  test_assert(chose(chooseCamera({{"cam1_2_2b", "cam1_2_11", "cam1_2_3"}, {}, 1, 2}),
                    "cam1_2_3", "name"));
  test_assert(chose(chooseCamera({{"cam1_2_2b", "cam1_2_2a"}, {}, 1, 2}), "cam1_2_2a", "name"));
  // Nothing frames either.
  CameraChoice none = chooseCamera({kTaliStage, {}, 7, std::nullopt});
  test_assert(chose(none, "", "no camera frames the listener"));
  test_assert(chose(chooseCamera({{}, {}, 1, 2}), "", "no camera frames the listener"));
}

} // namespace

int main()
{
  testNames();
  testVanilla();
  testByName();
  return test_end();
}
