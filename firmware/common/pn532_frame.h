#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

struct Pn532Tag {
  uint8_t uid[10] = {};
  uint8_t length = 0;
  uint8_t sak = 0;
};

inline bool parsePn532Tag(const uint8_t* frame, size_t count, Pn532Tag& tag) {
  if (count < 20 || frame[0] != 1 || frame[1] != 0 || frame[2] != 0 || frame[3] != 0xff) return false;
  const uint8_t payload = frame[4];
  if (payload < 12 || payload + 8U > count || uint8_t(payload + frame[5]) != 0 ||
      frame[6] != 0xd5 || frame[7] != 0x4b || frame[8] != 1) return false;

  uint8_t checksum = 0;
  for (size_t i = 6; i <= 6U + payload; ++i) checksum += frame[i];
  if (checksum != 0 || frame[7U + payload] != 0) return false;

  const uint8_t length = frame[13];
  if ((length != 4 && length != 7 && length != 10) || 8U + length > payload) return false;
  tag.length = length;
  tag.sak = frame[12];
  memcpy(tag.uid, frame + 14, length);
  return true;
}
