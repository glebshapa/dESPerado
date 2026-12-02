#pragma once

#include <stdint.h>

// Порядок команд соответствует сетке экранного пульта.
enum class TvKey : uint8_t {
  Power, Input, Mute,
  ChannelUp, Up, VolumeUp,
  Left, Ok, Right,
  ChannelDown, Down, VolumeDown,
  Back, Home, Menu,
  Count
};
constexpr int TV_KEY_COUNT = static_cast<int>(TvKey::Count);

enum class TvIrProtocol : uint8_t { None, Nec, Samsung, Sony, Rc5, Rc6, Panasonic, Rca, Raw };

struct TvIrSignal {
  TvIrProtocol protocol;
  uint8_t bits = 0;
  uint8_t carrierKhz = 0;
  uint16_t timingCount = 0;
  uint64_t value = 0;
  const uint16_t* timings = nullptr;

  constexpr TvIrSignal(TvIrProtocol protocol = TvIrProtocol::None, uint8_t bits = 0, uint64_t value = 0)
    : protocol(protocol), bits(bits), value(value) {}
  constexpr TvIrSignal(uint8_t carrierKhz, uint16_t timingCount, const uint16_t* timings)
    : protocol(TvIrProtocol::Raw), carrierKhz(carrierKhz), timingCount(timingCount), timings(timings) {}
  bool available() const { return protocol != TvIrProtocol::None; }
};

struct TvIrProfile {
  const char* name;
  TvIrSignal buttons[TV_KEY_COUNT];
};

struct TvIrBrand {
  const char* name;
  const TvIrProfile* profiles;
  int count;
};

extern const TvIrBrand TV_IR_BRANDS[];
extern const int TV_IR_BRAND_COUNT;
