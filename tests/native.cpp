#include "../firmware/common/pn532_frame.h"
#include "../firmware/desperado_os/include/net_export.h"
#include "../firmware/desperado_os/include/ok_button.h"
#include "../firmware/desperado_os/include/screen_calibration.h"
#include "../firmware/desperado_os/include/tv_match.h"
#include "../firmware/desperado_os/include/blocks.h"

#include <cassert>
#include <cstring>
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

static const TvIrProfile& findTvProfile(const char* brand, const char* profile) {
  for (int i = 0; i < TV_IR_BRAND_COUNT; ++i) {
    const TvIrBrand& entry = TV_IR_BRANDS[i];
    if (std::strcmp(entry.name, brand) != 0) continue;
    for (int j = 0; j < entry.count; ++j) {
      if (std::strcmp(entry.profiles[j].name, profile) == 0) return entry.profiles[j];
    }
  }
  assert(false && "profile not found");
  return TV_IR_BRANDS[0].profiles[0];
}

static const TvIrSignal& button(const TvIrProfile& profile, TvKey key) {
  return profile.buttons[static_cast<int>(key)];
}

static void checkTvProfiles() {
  using Protocol = TvIrProtocol;
  for (int i = 0; i < TV_IR_BRAND_COUNT; ++i) {
    const TvIrBrand& brand = TV_IR_BRANDS[i];
    assert(brand.count > 0);
    for (int j = 0; j < brand.count; ++j) {
      const TvIrProfile& profile = brand.profiles[j];
      assert(button(profile, TvKey::Power).available());
      assert(button(profile, TvKey::Up).available() && button(profile, TvKey::Down).available());
      assert(button(profile, TvKey::Left).available() && button(profile, TvKey::Right).available());
      if (std::strcmp(profile.name, "ER22601A (RC5)") != 0) assert(button(profile, TvKey::Ok).available());
      assert(button(profile, TvKey::VolumeUp).available() && button(profile, TvKey::VolumeDown).available());
      for (const TvIrSignal& signal : profile.buttons) {
        if (signal.protocol == Protocol::Raw) {
          assert(signal.timings && signal.carrierKhz > 0);
          assert(signal.timingCount % 2 == 1 && signal.timingCount <= 1024);
          assert(signal.timings[0] != 0);
        } else if (signal.available()) {
          assert(signal.bits > 0 && signal.bits < 64 && signal.value < (1ULL << signal.bits));
        }
      }
    }
  }

  const auto& hisense = findTvProfile("Hisense", "32A4HAU / 65K3300UW");
  const auto& hisenseAlt = findTvProfile("Hisense", "55K3201GUWUS");
  assert(button(hisense, TvKey::Power).value == 0x00FDB04FUL);
  assert(button(hisense, TvKey::Input).value == 0x00FD48B7UL);
  assert(button(hisenseAlt, TvKey::Power).value == 0x20DF10EFUL);
  assert(button(hisenseAlt, TvKey::ChannelUp).value == 0x20DF00FFUL);
  assert(button(hisense, TvKey::Up).value != button(hisenseAlt, TvKey::Up).value);
  assert(button(findTvProfile("Samsung", "AA59-00443A"), TvKey::Power).value == 0xE0E040BFUL);
  assert(button(findTvProfile("Sony", "KDL-46W905A / FW-75BZ40H"), TvKey::Power).value == 0xA90U);
  assert(button(findTvProfile("Panasonic", "TX-40HX800B / TX-42AS650E"), TvKey::Power).value == 0x40040100BCBDULL);
  assert(button(findTvProfile("TCL", "LED49D2930"), TvKey::Power).value == 0xAB054FUL);
  const auto& xiaomi = findTvProfile("Xiaomi", "Набор 5122");
  assert(button(xiaomi, TvKey::Power).protocol == Protocol::Raw);
  assert(!button(xiaomi, TvKey::Input).available());
}

static void checkTvSearch() {
  std::vector<TvCandidate> candidates;
  for (int b = 0; b < TV_IR_BRAND_COUNT; ++b)
    for (int p = 0; p < TV_IR_BRANDS[b].count; ++p)
      candidates.push_back({&TV_IR_BRANDS[b], &TV_IR_BRANDS[b].profiles[p]});
  const auto& hisense = findTvProfile("Hisense", "32A4HAU / 65K3300UW");
  auto power = tvProbes(candidates, TvKey::Power);
  assert(power.size() < candidates.size());
  for (const auto& probe : power) {
    bool match = sameTvSignal(probe.key(TvKey::Power), button(hisense, TvKey::Power));
    filterTvMatches(candidates, TvKey::Power, probe.key(TvKey::Power), match);
    if (match) break;
  }
  assert(candidates.size() >= 2 && tvProbes(candidates, TvKey::VolumeUp).size() == 1);
  filterTvMatches(candidates, TvKey::Menu, button(hisense, TvKey::Menu), true);
  assert(candidates.size() == 1 && candidates[0].profile == &hisense);
  filterTvMatches(candidates, TvKey::Power, button(hisense, TvKey::Power), false);
  assert(candidates.empty());
  assert(button(findTvProfile("Hisense", "ER22601A (RC5)"), TvKey::Power).value == 12);
  assert(button(findTvProfile("Hisense", "Roku TV"), TvKey::Power).value == 0x61A0F00F);
}

static void checkBlocks() {
  for (int i = 0; i < 7; ++i) {
    Blocks board;
    board.spawn(i);
    auto original = board.shape;
    for (int j = 0; j < 4; ++j) board.rotate();
    assert(board.shape == original);
    while (board.move(-1, 0)) {}
    assert(!board.move(-1, 0));
    while (board.move(0, 1)) {}
    assert(!board.move(0, 1));
    board.lock();
    int occupied = 0;
    for (auto row : board.rows) occupied += __builtin_popcount(row);
    assert(occupied == 4);
  }
  Blocks board;
  board.spawn(1);
  board.y = Blocks::height - 2;
  for (int i = board.y; i < Blocks::height; ++i) board.rows[i] = 0x3ff ^ (3 << (board.x + 1));
  board.rows[1] = 1;
  board.lock();
  assert(board.lines == 2 && board.rows[3] == 1 && !board.rows[1]);
}

int main() {
  checkTvSearch();
  checkBlocks();
  checkScreenCalibration();
  checkOkButton();
  checkTvProfiles();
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
