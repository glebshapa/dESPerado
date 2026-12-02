#include "../firmware/common/pn532_frame.h"
#include "../firmware/desperado_os/include/net_export.h"
#include "../firmware/desperado_os/include/ok_button.h"
#include "../firmware/desperado_os/include/screen_calibration.h"

#include <cassert>
#include <vector>

static std::vector<uint8_t> tagFrame(uint8_t uidLength) {
  const uint8_t payload = 8 + uidLength;
  std::vector<uint8_t> frame{1, 0, 0, 0xff, payload, uint8_t(-payload),
                             0xd5, 0x4b, 1, 1, 0, 0x44, 0, uidLength};
  for (uint8_t i = 0; i < uidLength; ++i) frame.push_back(4 + i);
  uint8_t checksum = 0;
  for (size_t i = 6; i < frame.size(); ++i) checksum += frame[i];
  frame.push_back(uint8_t(-checksum));
  frame.push_back(0);
  return frame;
}

static void checkScreenCalibration() {
  const ScreenCorners full;
  assert(full.isDefault() && full.isValid());
  const ScreenProjection fullProjection(full);
  for (int y = 0; y < SCREEN_H; ++y) {
    for (int x = 0; x < SCREEN_W; ++x) {
      assert(fullProjection.sourceIndex(x, y) == y * SCREEN_W + x);
    }
  }

  ScreenCorners adjusted;
  assert(!adjusted.move(0, -1, 0));
  assert(!adjusted.move(0, SCREEN_W / 4 + 1, 0));
  assert(adjusted.move(0, 17, 7));
  assert(adjusted.move(1, -3, 10));
  assert(adjusted.move(2, -15, -20));
  assert(adjusted.move(3, 7, -5));
  assert(!adjusted.isDefault() && adjusted.isValid());
  const ScreenCorners flipped = adjusted.flipped();
  assert(flipped.isValid());

  const ScreenProjection projection(adjusted);
  const ScreenProjection rotatedProjection(flipped);
  for (int i = 0; i < 4; ++i) {
    const ScreenPoint& original = adjusted.points[i];
    const ScreenPoint& rotated = flipped.points[(i + 2) % 4];
    const int expected = full.points[i].y * SCREEN_W + full.points[i].x;
    assert(projection.sourceIndex(original.x, original.y) == expected);
    assert(rotatedProjection.sourceIndex(rotated.x, rotated.y) == SCREEN_W * SCREEN_H - 1 - expected);
  }
  assert(projection.sourceIndex(0, 0) == -1);
  assert(projection.sourceIndex(SCREEN_W - 1, SCREEN_H - 1) == -1);
  assert(projection.sourceIndex(140, 0) == -1);
  assert(projection.sourceIndex(140, 120) >= 0);
  adjusted.points[1] = {SCREEN_W, 10};
  assert(!adjusted.isValid());
  adjusted.points[1] = {INT16_MIN, INT16_MIN};
  adjusted.points[2] = {INT16_MAX, INT16_MAX};
  assert(!adjusted.isValid());
}

static void checkOkButton() {
  OkButton ok;
  assert(ok.sample(false, 0) == OkButton::None);
  assert(ok.sample(true, 10) == OkButton::None);
  assert(ok.sample(false, 150) == OkButton::Click);
  assert(ok.sample(false, 151) == OkButton::None);
  const uint32_t started = UINT32_MAX - 100;
  assert(ok.sample(true, started) == OkButton::None);
  assert(ok.sample(true, started + 9999) == OkButton::None);
  assert(ok.sample(true, started + 10000) == OkButton::ResetScreen);
  assert(ok.sample(true, started + 20000) == OkButton::None);
  assert(ok.sample(false, started + 21000) == OkButton::None);
  assert(ok.sample(true, started + 22000) == OkButton::None);
  assert(ok.sample(false, started + 22100) == OkButton::Click);
}

int main() {
  checkScreenCalibration();
  checkOkButton();
  assert(netExport::html("Кафе <&\"'") == "Кафе &lt;&amp;&quot;&#39;");
  assert(netExport::csv("Lab,\"2\"") == "\"Lab,\"\"2\"\"\"");
  assert(netExport::csv("\t=2+2") == "\"' =2+2\"");
  assert(netExport::csv(" network") == "\" network\"");
  assert(netExport::url("/Wi-Fi/A&B +.html") == "%2FWi-Fi%2FA%26B%20%2B.html");
  assert(netExport::visibleFileName("мой отчет.html"));
  assert(!netExport::visibleFileName(".hidden"));
  assert(!netExport::visibleFileName("folder/file.txt"));
  assert(!netExport::visibleFileName("folder\\file.txt"));
  assert(!netExport::visibleFileName(std::string("file\0name", 9)));

  for (uint8_t length : {4, 7, 10}) {
    auto frame = tagFrame(length);
    Pn532Tag tag;
    assert(parsePn532Tag(frame.data(), frame.size(), tag));
    assert(tag.length == length && tag.uid[0] == 4 && tag.uid[length - 1] == length + 3);
    assert(!parsePn532Tag(frame.data(), frame.size() - 1, tag));
    frame.back() = 1;
    assert(!parsePn532Tag(frame.data(), frame.size(), tag));
  }
  auto unsupported = tagFrame(5);
  Pn532Tag tag;
  assert(!parsePn532Tag(unsupported.data(), unsupported.size(), tag));
}
