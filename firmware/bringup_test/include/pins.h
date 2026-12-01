#pragma once

// === SPI3: SX1276 LoRa (868 MHz) — dedicated bus ===
#define PIN_LORA_SCK    4
#define PIN_LORA_MISO   5
#define PIN_LORA_MOSI   6
#define PIN_LORA_CS     7
#define PIN_LORA_RST    15
#define PIN_LORA_DIO0   16
#define PIN_LORA_DIO1   17

// === SPI2 (FSPI): TFT ST7789v3 + microSD — shared bus ===
#define PIN_SPI2_SCK    12
#define PIN_SPI2_MOSI   11
#define PIN_SPI2_MISO   13
#define PIN_TFT_CS      10
#define PIN_TFT_DC      14
#define PIN_TFT_RST     21
#define PIN_TFT_BLK     47
#define PIN_SD_CS       9

// === I2C0: PN532 V3 (DIP: SEL0=ON, SEL1=OFF, addr 0x24) ===
#define PIN_I2C_SDA     8
#define PIN_I2C_SCL     18
#define PIN_PN532_IRQ   41

// === Input: AD Keyboard 5-key (ADC1, strictly 3.3V!) ===
#define PIN_AD_KEYS     1
#define PIN_BTN_BOOT    0

enum KeyId : uint8_t {
  KEY_NONE = 0,
  KEY_LEFT,
  KEY_UP,
  KEY_DOWN,
  KEY_RIGHT,
  KEY_OK
};

// Measured on dESPerado Rev 1.1 (GPIO1, ADC_11db, C5=100nF):
// LEFT=0mV, UP=460mV, DOWN=1044mV, RIGHT=1613mV, OK=2378mV, IDLE=3184mV
inline KeyId decodeKeyMv(int mv) {
  if (mv < 230)  return KEY_LEFT;
  if (mv < 750)  return KEY_UP;
  if (mv < 1330) return KEY_DOWN;
  if (mv < 1995) return KEY_RIGHT;
  if (mv < 2780) return KEY_OK;
  return KEY_NONE;
}

// === Infrared (Hardware RMT / IRremoteESP8266) ===
#define PIN_IR_RX       39
#define PIN_IR_TX       40
