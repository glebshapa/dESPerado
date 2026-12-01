#pragma once
#include <Arduino.h>

// ============================================================
// dESPerado OS — Конфигурация железа (Rev 1.1)
// Альбомная ориентация 280x240 (rotation=1: старый верх -> лево)
// Управление 100% с 5 кнопок AD Keyboard (без кнопки BOOT!)
// ============================================================
#define FW_VERSION "2.2.0"

// Безопасный режим до впайки электролитов E1 (470мкФ) и E2-E4 (100мкФ):
// 1 = мощность LoRa TX ограничена +2 dBm, яркость по умолчанию 60%
// 0 = полный режим после впайки E1-E4 (LoRa TX до +20 dBm)
#ifndef SAFE_NO_ELECTROLYTICS
#define SAFE_NO_ELECTROLYTICS 1
#endif

#if SAFE_NO_ELECTROLYTICS
  #define LORA_MAX_TX_DBM 2
#else
  #define LORA_MAX_TX_DBM 20
#endif

// === SPI3: SX1276 LoRa (868 МГц) — выделенная шина ===
#define PIN_LORA_SCK    4
#define PIN_LORA_MISO   5
#define PIN_LORA_MOSI   6
#define PIN_LORA_CS     7
#define PIN_LORA_RST    15
#define PIN_LORA_DIO0   16
#define PIN_LORA_DIO1   17

// === SPI2 (FSPI): TFT ST7789v3 + microSD — общая шина ===
#define PIN_SPI2_SCK    12
#define PIN_SPI2_MOSI   11
#define PIN_SPI2_MISO   13
#define PIN_TFT_CS      10
#define PIN_TFT_DC      14
#define PIN_TFT_RST     21
#define PIN_TFT_BLK     47
#define PIN_SD_CS       9

// === I2C0: PN532 V3 (DIP: 1=ON, 2=OFF, addr 0x24) ===
#define PIN_I2C_SDA     8
#define PIN_I2C_SCL     18
#define PIN_PN532_IRQ   41

// === Управление: только AD Keyboard (ADC1, строго 3.3V!) ===
#define PIN_AD_KEYS     1

// === ИК-модули (38 кГц) ===
#define PIN_IR_RX       39
#define PIN_IR_TX       40

// === Размеры экрана ST7789v3 в альбомной ориентации (rotation = 1) ===
#define SCREEN_W        280
#define SCREEN_H        240
#define DEFAULT_ROT     1

// === Палитра RGB565 ===
#define COL_BG          0x08A2  // глубокий графит
#define COL_CARD        0x1946  // карточка
#define COL_CARD_SEL    0x132B  // выделенный пункт
#define COL_BORDER      0x2A69  // рамка
#define COL_HEADER      0x1147  // шапка
#define COL_TEXT        0xF7BE  // основной белый
#define COL_MUTED       0x94B2  // приглушённый серый
#define COL_ACCENT      0x269D  // бирюзовый акцент
#define COL_GREEN       0x368F  // успех / PASS
#define COL_YELLOW      0xFDE4  // предупреждение
#define COL_RED         0xF38E  // ошибка / отмена
#define COL_ORANGE      0xFC84  // LoRa
#define COL_PURPLE      0xB39F  // инструменты

// === Папки на microSD ===
#define DIR_ROOT        "/desperado"
#define DIR_LORA        "/desperado/lora"
#define DIR_NFC         "/desperado/nfc"
#define DIR_WIFI        "/desperado/wifi"
#define DIR_IR          "/desperado/ir"
#define DIR_NOTES       "/desperado/notes"

// === 5 кнопок AD Keyboard (0 / 460 / 1044 / 1613 / 2378 / 3184 мВ) ===
enum KeyId : uint8_t {
  KEY_NONE = 0,
  KEY_LEFT,
  KEY_UP,
  KEY_DOWN,
  KEY_RIGHT,
  KEY_OK
};

inline KeyId decodeKeyMv(int mv) {
  if (mv < 230)  return KEY_LEFT;
  if (mv < 750)  return KEY_UP;
  if (mv < 1330) return KEY_DOWN;
  if (mv < 1995) return KEY_RIGHT;
  if (mv < 2780) return KEY_OK;
  return KEY_NONE;
}
