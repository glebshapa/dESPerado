#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <SD.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <vector>
#include "config.h"

// Буфер кадра 280x240 RGB565 в Octal PSRAM (освобождает 134 КБ SRAM для Wi-Fi/BLE)
class PsramCanvas16 : public Adafruit_GFX {
public:
  PsramCanvas16(uint16_t w, uint16_t h);
  ~PsramCanvas16();
  void drawPixel(int16_t x, int16_t y, uint16_t color) override;
  void fillScreen(uint16_t color) override;
  void drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) override;
  void drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) override;
  void fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) override;
  void clipRows(int top, int end);
  void resetClip() { clipRows(0, _height); }
  uint16_t* getBuffer() const { return _buf; }
private:
  uint16_t* _buf = nullptr;
  int _clipTop = 0;
  int _clipEnd;
};

constexpr const uint8_t* UI_FONT = u8g2_font_9x15_t_cyrillic;
extern SPIClass spi2;
extern SPIClass spi3;
extern Adafruit_ST7789 tft;
extern PsramCanvas16* canvas;
extern U8G2_FOR_ADAFRUIT_GFX u8f;
extern Preferences prefs;

struct HwState {
  bool sdReady = false;
  bool pn532Ready = false;
  bool sx1276Ready = false;
  uint8_t sxVersion = 0;
  uint32_t pnVersion = 0;
  uint8_t brightness = 60;
  uint8_t rotation = DEFAULT_ROT;
  bool wifiActive = false;
  bool wifiConnected = false;
  String wifiIp = "";
  bool bleInited = false;
  bool loraActive = false;
};

extern HwState hw;

void hwInitAll();

// Безопасное управление радиомодулями (одновременно активен только 1)
void radioAllOff();
void sx1276HardwareSleep();
uint8_t sx1276ReadRegRaw(uint8_t addr);
void pn532RfOff();

// Кнопки AD Keyboard. repeatLR включает повтор горизонтальных стрелок.
int inputReadMv();
KeyId inputPoll(bool repeatLR = false);
void inputWaitRelease();

// UTF-8 безопасная работа со строками (кириллица без обрыва байтов)
String utf8Clip(const String& s, int maxChars);

// Экран и виджеты (280x240 альбомная)
void uiSetBrightness(uint8_t pct);
void uiSetRotation(uint8_t rot);
ScreenCorners uiScreenCorners();
bool uiSaveScreenCorners(const ScreenCorners& corners);
void uiBegin(const char* title, uint16_t accent = COL_ACCENT);
inline void uiBegin(const String& title, uint16_t accent = COL_ACCENT) { uiBegin(title.c_str(), accent); }
void uiFooter(const char* hint);
inline void uiFooter(const String& hint) { uiFooter(hint.c_str()); }
void uiFlush(const ScreenCorners* preview = nullptr);
void uiFlushRows(int top, int end, const ScreenCorners* preview);
void uiText(int x, int y, const String& s, uint16_t color = COL_TEXT, const uint8_t* font = nullptr);
void uiTextCenter(int y, const String& s, uint16_t color = COL_TEXT, const uint8_t* font = nullptr);
void uiToast(const char* line1, const char* line2 = "", uint16_t color = COL_GREEN, uint16_t ms = 1100);
inline void uiToast(const String& l1, const String& l2, uint16_t color = COL_GREEN, uint16_t ms = 1100) {
  uiToast(l1.c_str(), l2.c_str(), color, ms);
}
bool uiConfirm(const char* title, const char* line1, const char* line2 = "");

// Полноценная экранная клавиатура (abc / ABC / 123 / абв) с экранной кнопкой [ОТМ] и [ОК]
bool uiKeyboard(const char* title, String& outText, int maxLen = 48, bool maskInput = false);

// Работа с microSD (безопасно на общей шине SPI2)
bool sdMount();
bool sdWriteFile(const String& path, const String& content);
bool sdAppendFile(const String& path, const String& line);
bool sdDeleteFile(const String& path);
String sdReadFile(const String& path, size_t maxBytes = 3072);
std::vector<String> sdListFiles(const String& dirPath, size_t maxEntries = SIZE_MAX);
String sdNextFileName(const String& dirPath, const char* prefix, const char* ext, bool preferBaseName = false);
String sanitizeFileName(const String& raw);
