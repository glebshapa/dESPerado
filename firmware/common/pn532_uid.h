#pragma once

#include <Adafruit_PN532.h>
#include <Wire.h>

#include "pn532_frame.h"

inline bool configurePn532Polling(Adafruit_PN532& reader, TwoWire& wire) {
  if (!reader.SAMConfig() || !reader.setPassiveActivationRetries(0)) return false;
  // The library waits for the RFConfiguration response without consuming it.
  constexpr uint8_t expected[] = {1, 0, 0, 0xff, 2, 0xfe, 0xd5, 0x33, 0xf8, 0};
  if (wire.requestFrom(uint8_t(0x24), uint8_t(sizeof(expected))) != sizeof(expected)) return false;
  bool valid = true;
  for (uint8_t byte : expected) valid &= wire.read() == byte;
  return valid;
}

// PN532 I2C prepends a status byte to the normal information frame.
inline bool readPn532Tag(Adafruit_PN532& reader, TwoWire& wire, Pn532Tag& tag, uint16_t timeout) {
  uint8_t cmd[] = {PN532_COMMAND_INLISTPASSIVETARGET, 1, PN532_MIFARE_ISO14443A};
  if (!reader.sendCommandCheckAck(cmd, sizeof(cmd), timeout)) return false;

  uint8_t frame[64];
  const size_t count = wire.requestFrom(uint8_t(0x24), uint8_t(sizeof(frame)));
  for (size_t i = 0; i < count; ++i) {
    const int value = wire.read();
    if (value < 0) return false;
    frame[i] = static_cast<uint8_t>(value);
  }
  return parsePn532Tag(frame, count, tag);
}
