#include "hw_core.h"
#include "ok_button.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include <math.h>
#include <atomic>
#include <new>

// ============================================================
// PsramCanvas16 — буфер 280x240 RGB565 в Octal PSRAM (134 КБ)
// ============================================================
PsramCanvas16::PsramCanvas16(uint16_t w, uint16_t h) : Adafruit_GFX(w, h) {
  size_t bytes = (size_t)w * h * sizeof(uint16_t);
  _buf = (uint16_t*)ps_malloc(bytes);
  if (!_buf) _buf = (uint16_t*)malloc(bytes);
  if (_buf) memset(_buf, 0, bytes);
}

PsramCanvas16::~PsramCanvas16() {
  if (_buf) free(_buf);
}

void PsramCanvas16::drawPixel(int16_t x, int16_t y, uint16_t color) {
  if (!_buf || x < 0 || y < 0 || x >= _width || y >= _height) return;
  _buf[y * _width + x] = color;
}

void PsramCanvas16::fillScreen(uint16_t color) {
  if (!_buf) return;
  uint32_t n = (uint32_t)_width * _height;
  for (uint32_t i = 0; i < n; i++) _buf[i] = color;
}

void PsramCanvas16::drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color) {
  if (!_buf || y < 0 || y >= _height || w <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (x + w > _width) w = _width - x;
  if (w <= 0) return;
  uint16_t* row = _buf + y * _width + x;
  for (int16_t i = 0; i < w; i++) row[i] = color;
}

void PsramCanvas16::drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color) {
  if (!_buf || x < 0 || x >= _width || h <= 0) return;
  if (y < 0) { h += y; y = 0; }
  if (y + h > _height) h = _height - y;
  if (h <= 0) return;
  uint16_t* p = _buf + y * _width + x;
  for (int16_t i = 0; i < h; i++, p += _width) *p = color;
}

void PsramCanvas16::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color) {
  if (!_buf || w <= 0 || h <= 0) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > _width) w = _width - x;
  if (y + h > _height) h = _height - y;
  if (w <= 0 || h <= 0) return;
  for (int16_t r = 0; r < h; r++) {
    uint16_t* row = _buf + (y + r) * _width + x;
    for (int16_t c = 0; c < w; c++) row[c] = color;
  }
}

// ============================================================
// Глобальные объекты железа
// ============================================================
SPIClass spi2(FSPI);
SPIClass spi3(HSPI);
Adafruit_ST7789 tft(&spi2, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
PsramCanvas16* canvas = nullptr;
U8G2_FOR_ADAFRUIT_GFX u8f;
Preferences prefs;
HwState hw;
static constexpr char SCREEN_CORNERS_KEY[] = "screen_quad";
static ScreenCorners s_screenCorners; // Координаты при DEFAULT_ROT.

// ============================================================
// UTF-8 безопасная обрезка строк (не рвёт кириллицу!)
// ============================================================
String utf8Clip(const String& s, int maxChars) {
  int chars = 0;
  size_t i = 0;
  while (i < s.length()) {
    uint8_t c = (uint8_t)s[i];
    size_t step = 1;
    if ((c & 0xE0) == 0xC0) step = 2;
    else if ((c & 0xF0) == 0xE0) step = 3;
    else if ((c & 0xF8) == 0xF0) step = 4;
    if (chars >= maxChars) return s.substring(0, i);
    i += step;
    chars++;
  }
  return s;
}

// ============================================================
// SX1276 / PN532 / Wi-Fi — безопасное управление радио
// ============================================================
uint8_t sx1276ReadRegRaw(uint8_t addr) {
  spi3.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_LORA_CS, LOW);
  spi3.transfer(addr & 0x7F);
  uint8_t v = spi3.transfer(0x00);
  digitalWrite(PIN_LORA_CS, HIGH);
  spi3.endTransaction();
  return v;
}

static void sx1276WriteRegRaw(uint8_t addr, uint8_t val) {
  spi3.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_LORA_CS, LOW);
  spi3.transfer(addr | 0x80);
  spi3.transfer(val);
  digitalWrite(PIN_LORA_CS, HIGH);
  spi3.endTransaction();
}

void sx1276HardwareSleep() {
  if (hw.sx1276Ready) sx1276WriteRegRaw(0x01, 0x80);
  hw.loraActive = false;
}

// Выключает ВЧ-поле 13.56 МГц на PN532 и чисто вычитывает ACK/ответ (без рассинхронизации I2C!)
void pn532RfOff() {
  if (!hw.pn532Ready) return;
  const uint8_t frame[] = { 0x00, 0x00, 0xFF, 0x04, 0xFC, 0xD4, 0x32, 0x01, 0x00, 0xF9, 0x00 };
  Wire.beginTransmission(0x24);
  Wire.write(frame, sizeof(frame));
  if (Wire.endTransmission() != 0) return;
  delay(8);
  // Вычитываем ACK (7 байт)
  Wire.requestFrom((uint8_t)0x24, (uint8_t)8);
  while (Wire.available()) Wire.read();
  delay(8);
  // Вычитываем ответ (9 байт: RDY + 00 00 FF 02 FE D5 33 F8 00)
  Wire.requestFrom((uint8_t)0x24, (uint8_t)12);
  while (Wire.available()) Wire.read();
}

void radioAllOff() {
  sx1276HardwareSleep();
  pn532RfOff();
  if (WiFi.getMode() != WIFI_OFF) {
    esp_wifi_set_promiscuous(false);
    WiFi.mode(WIFI_OFF);
  }
  hw.wifiActive = false;
  hw.wifiConnected = false;
  hw.wifiIp = "";
}

// ============================================================
// Экран 280x240 и виджеты
// ============================================================
void uiSetBrightness(uint8_t pct) {
  if (pct < 20) pct = 20;
  if (pct > 100) pct = 100;
  hw.brightness = pct;
  ledcWrite(0, (uint8_t)((uint16_t)pct * 255 / 100));
  prefs.putUChar("bright", pct);
}

void uiSetRotation(uint8_t rot) {
  hw.rotation = (rot == 3) ? 3 : 1;
  digitalWrite(PIN_SD_CS, HIGH);
  tft.setRotation(hw.rotation);
  prefs.putUChar("rot_v2", hw.rotation);
}

ScreenCorners uiScreenCorners() {
  return hw.rotation == DEFAULT_ROT ? s_screenCorners : s_screenCorners.flipped();
}

bool uiSaveScreenCorners(const ScreenCorners& corners) {
  if (!corners.isValid()) return false;
  const ScreenCorners saved = hw.rotation == DEFAULT_ROT ? corners : corners.flipped();
  if (prefs.putBytes(SCREEN_CORNERS_KEY, saved.points, sizeof(saved.points)) != sizeof(saved.points)) {
    return false;
  }
  s_screenCorners = saved;
  Serial.println("[TFT] Calibration saved");
  return true;
}

void uiText(int x, int y, const String& s, uint16_t color, const uint8_t* font) {
  if (!canvas) return;
  u8f.setFont(font ? font : u8g2_font_6x13_t_cyrillic);
  u8f.setFontMode(1);
  u8f.setForegroundColor(color);
  u8f.setCursor(x, y);
  u8f.print(s);
}

void uiTextCenter(int y, const String& s, uint16_t color, const uint8_t* font) {
  if (!canvas) return;
  const uint8_t* f = font ? font : u8g2_font_6x13B_t_cyrillic;
  u8f.setFont(f);
  int w = u8f.getUTF8Width(s.c_str());
  int x = (SCREEN_W - w) / 2;
  if (x < 4) x = 4;
  uiText(x, y, s, color, f);
}

void uiBegin(const char* title, uint16_t accent) {
  if (!canvas) return;
  canvas->fillScreen(COL_BG);
  canvas->fillRect(0, 0, SCREEN_W, 28, COL_HEADER);
  canvas->fillRect(0, 27, SCREEN_W, 2, accent);
  uiText(8, 19, title, COL_TEXT, u8g2_font_6x13B_t_cyrillic);

  int rx = SCREEN_W - 6;
  u8f.setFont(u8g2_font_6x13_t_cyrillic);

  const char* pwrTag = SAFE_NO_ELECTROLYTICS ? "SAFE" : "FULL";
  uint16_t pwrCol = SAFE_NO_ELECTROLYTICS ? COL_YELLOW : COL_GREEN;
  rx -= u8f.getUTF8Width(pwrTag);
  uiText(rx, 18, pwrTag, pwrCol, u8g2_font_6x13_t_cyrillic);

  const char* sdTag = hw.sdReady ? "SD" : "--";
  rx -= (u8f.getUTF8Width(sdTag) + 7);
  uiText(rx, 18, sdTag, hw.sdReady ? COL_GREEN : COL_MUTED, u8g2_font_6x13_t_cyrillic);

  if (hw.wifiConnected) {
    const char* wfTag = "WF";
    rx -= (u8f.getUTF8Width(wfTag) + 7);
    uiText(rx, 18, wfTag, COL_ACCENT, u8g2_font_6x13_t_cyrillic);
  }
}

void uiFooter(const char* hint) {
  if (!canvas) return;
  canvas->fillRect(0, SCREEN_H - 20, SCREEN_W, 20, COL_HEADER);
  canvas->drawFastHLine(0, SCREEN_H - 20, SCREEN_W, COL_BORDER);
  uiText(6, SCREEN_H - 6, hint, COL_MUTED, u8g2_font_6x13_t_cyrillic);
}

void uiFlush(const ScreenCorners* preview) {
  if (!canvas || !canvas->getBuffer()) return;
  const ScreenCorners corners = preview ? *preview : uiScreenCorners();
  uint16_t* pixels = canvas->getBuffer();
  digitalWrite(PIN_SD_CS, HIGH);
  if (corners.isDefault()) {
    tft.drawRGBBitmap(0, 0, pixels, SCREEN_W, SCREEN_H);
  } else {
    const ScreenProjection projection(corners);
    uint16_t row[SCREEN_W];
    tft.startWrite();
    tft.setAddrWindow(0, 0, SCREEN_W, SCREEN_H);
    for (int y = 0; y < SCREEN_H; ++y) {
      for (int x = 0; x < SCREEN_W; ++x) {
        const int source = projection.sourceIndex(x, y);
        row[x] = source < 0 ? ST77XX_BLACK : pixels[source];
      }
      tft.writePixels(row, SCREEN_W);
    }
    tft.endWrite();
  }
  digitalWrite(PIN_TFT_CS, HIGH);
}

void uiToast(const char* line1, const char* line2, uint16_t color, uint16_t ms) {
  if (!canvas) return;
  int bx = 22, by = 82, bw = SCREEN_W - 44, bh = (line2 && line2[0]) ? 66 : 46;
  canvas->fillRoundRect(bx, by, bw, bh, 8, COL_CARD);
  canvas->drawRoundRect(bx, by, bw, bh, 8, color);
  canvas->drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 7, color);
  uiTextCenter(by + 27, line1, color, u8g2_font_6x13B_t_cyrillic);
  if (line2 && line2[0]) {
    uiTextCenter(by + 48, line2, COL_TEXT, u8g2_font_6x13_t_cyrillic);
  }
  uiFlush();
  delay(ms);
}

bool uiConfirm(const char* title, const char* line1, const char* line2) {
  inputWaitRelease();
  int sel = 0; // 0 = Нет, 1 = Да
  while (true) {
    int bx = 24, by = 56, bw = SCREEN_W - 48, bh = 122;
    canvas->fillRoundRect(bx, by, bw, bh, 8, COL_CARD);
    canvas->drawRoundRect(bx, by, bw, bh, 8, COL_YELLOW);
    uiTextCenter(by + 22, title, COL_YELLOW, u8g2_font_6x13B_t_cyrillic);
    uiTextCenter(by + 46, line1, COL_TEXT, u8g2_font_6x13_t_cyrillic);
    if (line2 && line2[0]) uiTextCenter(by + 64, line2, COL_MUTED, u8g2_font_6x13_t_cyrillic);

    int yBtn = by + 84;
    canvas->fillRoundRect(bx + 18, yBtn, 86, 26, 5, sel == 0 ? COL_CARD_SEL : COL_BG);
    canvas->drawRoundRect(bx + 18, yBtn, 86, 26, 5, sel == 0 ? COL_ACCENT : COL_BORDER);
    uiText(bx + 46, yBtn + 17, "Нет", sel == 0 ? COL_TEXT : COL_MUTED, u8g2_font_6x13B_t_cyrillic);

    canvas->fillRoundRect(bx + bw - 104, yBtn, 86, 26, 5, sel == 1 ? 0x6000 : COL_BG);
    canvas->drawRoundRect(bx + bw - 104, yBtn, 86, 26, 5, sel == 1 ? COL_RED : COL_BORDER);
    uiText(bx + bw - 72, yBtn + 17, "Да", sel == 1 ? COL_RED : COL_MUTED, u8g2_font_6x13B_t_cyrillic);
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_LEFT || k == KEY_RIGHT) sel = 1 - sel;
    else if (k == KEY_OK) { inputWaitRelease(); return sel == 1; }
    delay(15);
  }
}

void uiDrawMenuList(const char* const* items, int count, int selected, int startY, int rowH) {
  if (!canvas) return;
  int maxVisible = (SCREEN_H - 24 - startY) / rowH;
  if (maxVisible < 1) maxVisible = 1;
  int topIdx = 0;
  if (selected >= maxVisible) topIdx = selected - maxVisible + 1;

  for (int i = 0; i < maxVisible && (topIdx + i) < count; i++) {
    int idx = topIdx + i;
    int y = startY + i * rowH;
    bool sel = (idx == selected);
    canvas->fillRoundRect(8, y, SCREEN_W - 18, rowH - 3, 6, sel ? COL_CARD_SEL : COL_CARD);
    canvas->drawRoundRect(8, y, SCREEN_W - 18, rowH - 3, 6, sel ? COL_ACCENT : COL_BORDER);
    if (sel) canvas->fillRect(10, y + 4, 3, rowH - 11, COL_ACCENT);
    uiText(18, y + (rowH / 2) + 3, items[idx], sel ? COL_TEXT : 0xCE79,
           sel ? u8g2_font_6x13B_t_cyrillic : u8g2_font_6x13_t_cyrillic);
  }

  if (count > maxVisible) {
    int barH = maxVisible * rowH - 4;
    int thumbH = max(14, barH * maxVisible / count);
    int thumbY = startY + (barH - thumbH) * topIdx / (count - maxVisible);
    canvas->fillRect(SCREEN_W - 6, startY, 3, barH, COL_CARD);
    canvas->fillRect(SCREEN_W - 6, thumbY, 3, thumbH, COL_ACCENT);
  }
}

// ============================================================
// Кнопки: ТОЛЬКО 5 кнопок AD Keyboard (без кнопки BOOT!)
// ============================================================
static int sampleKeyMv() {
  uint32_t acc = 0;
  for (int i = 0; i < 8; i++) {
    acc += analogReadMilliVolts(PIN_AD_KEYS);
    delayMicroseconds(150);
  }
  return (int)(acc / 8);
}

static std::atomic<int> s_inputMv{3300};
static std::atomic<unsigned> s_stableKey{KEY_NONE};
static std::atomic<bool> s_okClick{false};
static std::atomic<bool> s_calibrationReset{false};
static bool s_inputTaskStarted = false;

static void sampleKeyInput() {
  static KeyId lastRaw = KEY_NONE;
  static uint32_t changedAt = 0;
  static OkButton ok;
  const int mv = sampleKeyMv();
  s_inputMv.store(mv);
  const KeyId raw = decodeKeyMv(mv);
  const uint32_t now = millis();
  if (raw != lastRaw) {
    lastRaw = raw;
    changedAt = now;
  }
  if (now - changedAt < 24) return;
  const OkButton::Event event = ok.sample(raw == KEY_OK, now);
  if (event == OkButton::ResetScreen) s_calibrationReset.store(true);
  if (event == OkButton::Click && raw == KEY_NONE) s_okClick.store(true);
  s_stableKey.store(raw);
}

static void inputSampleTask(void*) {
  while (true) {
    sampleKeyInput();
    delay(8);
  }
}

// Сохранение и вывод на TFT выполняются в потоке интерфейса.
static bool serviceScreenReset() {
  if (!s_inputTaskStarted) sampleKeyInput();
  if (!s_calibrationReset.exchange(false)) return false;
  s_okClick.store(false);
  const bool saved = !prefs.isKey(SCREEN_CORNERS_KEY) || prefs.remove(SCREEN_CORNERS_KEY);
  s_screenCorners = ScreenCorners{};
  Serial.println(saved ? "[TFT] Calibration reset" : "[TFT] Calibration reset: NVS write failed");
  uiFlush();
  return true;
}

int inputReadMv() {
  serviceScreenReset();
  return s_inputMv.load();
}

static KeyId s_polledKey = KEY_NONE;
static uint32_t s_holdMs = 0;
static uint32_t s_repMs = 0;

KeyId inputPoll(bool repeatLR) {
  if (serviceScreenReset()) return KEY_SCREEN_RESET;
  if (s_okClick.exchange(false)) return KEY_OK;
  const KeyId key = static_cast<KeyId>(s_stableKey.load());
  const uint32_t now = millis();
  if (key != s_polledKey) {
    s_polledKey = key;
    s_holdMs = s_repMs = now;
    return key == KEY_OK ? KEY_NONE : key;
  }
  const bool repeats = key == KEY_UP || key == KEY_DOWN ||
                       (repeatLR && (key == KEY_LEFT || key == KEY_RIGHT));
  if (repeats && now - s_holdMs > 420 && now - s_repMs > 130) {
    s_repMs = now;
    return key;
  }
  return KEY_NONE;
}

void inputWaitRelease() {
  unsigned long t0 = millis();
  while (millis() - t0 < 1500) {
    serviceScreenReset();
    if (s_stableKey.load() == KEY_NONE && decodeKeyMv(s_inputMv.load()) == KEY_NONE) break;
    delay(10);
  }
  s_okClick.store(false);
  s_polledKey = static_cast<KeyId>(s_stableKey.load());
}

// ============================================================
// microSD на общей шине SPI2
// ============================================================
bool sdMount() {
  digitalWrite(PIN_TFT_CS, HIGH);
  SD.end();
  if (!SD.begin(PIN_SD_CS, spi2, 4000000)) {
    hw.sdReady = false;
    digitalWrite(PIN_SD_CS, HIGH);
    return false;
  }
  hw.sdReady = (SD.cardType() != CARD_NONE);
  if (hw.sdReady) {
    if (!SD.exists(DIR_ROOT))  SD.mkdir(DIR_ROOT);
    if (!SD.exists(DIR_LORA))  SD.mkdir(DIR_LORA);
    if (!SD.exists(DIR_NFC))   SD.mkdir(DIR_NFC);
    if (!SD.exists(DIR_WIFI))  SD.mkdir(DIR_WIFI);
    if (!SD.exists(DIR_IR))    SD.mkdir(DIR_IR);
    if (!SD.exists(DIR_NOTES)) SD.mkdir(DIR_NOTES);
  }
  digitalWrite(PIN_SD_CS, HIGH);
  return hw.sdReady;
}

bool sdWriteFile(const String& path, const String& content) {
  if (path.isEmpty() || (!hw.sdReady && !sdMount())) return false;
  digitalWrite(PIN_TFT_CS, HIGH);
  if (SD.exists(path)) { digitalWrite(PIN_SD_CS, HIGH); return false; }
  File f = SD.open(path, FILE_WRITE);
  if (!f) { digitalWrite(PIN_SD_CS, HIGH); return false; }
  const bool complete = f.print(content) == content.length();
  f.close();
  if (!complete) SD.remove(path);
  digitalWrite(PIN_SD_CS, HIGH);
  return complete;
}

bool sdAppendFile(const String& path, const String& line) {
  if (!hw.sdReady && !sdMount()) return false;
  digitalWrite(PIN_TFT_CS, HIGH);
  File f = SD.open(path, FILE_APPEND);
  if (!f) { digitalWrite(PIN_SD_CS, HIGH); return false; }
  const bool complete = f.println(line) == line.length() + 2;
  f.close();
  digitalWrite(PIN_SD_CS, HIGH);
  return complete;
}

bool sdDeleteFile(const String& path) {
  if (!hw.sdReady && !sdMount()) return false;
  digitalWrite(PIN_TFT_CS, HIGH);
  bool ok = SD.remove(path);
  digitalWrite(PIN_SD_CS, HIGH);
  return ok;
}

String sdReadFile(const String& path, size_t maxBytes) {
  if (!hw.sdReady && !sdMount()) return "";
  digitalWrite(PIN_TFT_CS, HIGH);
  File f = SD.open(path, FILE_READ);
  if (!f) { digitalWrite(PIN_SD_CS, HIGH); return ""; }
  String out;
  while (f.available() && out.length() < maxBytes) out += (char)f.read();
  f.close();
  digitalWrite(PIN_SD_CS, HIGH);
  return out;
}

std::vector<String> sdListFiles(const String& dirPath, size_t maxEntries) {
  std::vector<String> res;
  if (!hw.sdReady && !sdMount()) return res;
  digitalWrite(PIN_TFT_CS, HIGH);
  File dir = SD.open(dirPath);
  if (dir && dir.isDirectory()) {
    File entry = dir.openNextFile();
    while (entry && res.size() < maxEntries) {
      if (!entry.isDirectory()) {
        String name = String(entry.name());
        int slash = name.lastIndexOf('/');
        if (slash >= 0) name = name.substring(slash + 1);
        if (!name.startsWith(".")) res.push_back(name);
      }
      entry.close();
      entry = dir.openNextFile();
    }
    entry.close();
    dir.close();
  }
  digitalWrite(PIN_SD_CS, HIGH);
  return res;
}

String sdNextFileName(const String& dirPath, const char* prefix, const char* ext, bool preferBaseName) {
  if (!hw.sdReady && !sdMount()) return "";
  digitalWrite(PIN_TFT_CS, HIGH);
  if (preferBaseName) {
    const String base = dirPath + "/" + prefix + "." + ext;
    if (!SD.exists(base)) { digitalWrite(PIN_SD_CS, HIGH); return base; }
  }
  for (int i = 1; i <= 999; i++) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%s/%s_%03d.%s", dirPath.c_str(), prefix, i, ext);
    if (!SD.exists(buf)) { digitalWrite(PIN_SD_CS, HIGH); return String(buf); }
  }
  digitalWrite(PIN_SD_CS, HIGH);
  return "";
}

String sanitizeFileName(const String& raw) {
  String out;
  for (size_t i = 0; i < raw.length() && out.length() < 20; i++) {
    char c = raw[i];
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '_' || c == '-') out += c;
    else if (c == ' ') out += '_';
  }
  return out;
}

// ============================================================
// Красивая анимация включения dESPerado OS (280x240, ~1.8 сек)
// ============================================================
static void drawCornerBrackets(int pad, int len, uint16_t col) {
  int x0 = pad, y0 = pad, x1 = SCREEN_W - 1 - pad, y1 = SCREEN_H - 1 - pad;
  // Верх-лево
  canvas->drawFastHLine(x0, y0, len, col); canvas->drawFastVLine(x0, y0, len, col);
  canvas->drawFastHLine(x0, y0 + 1, len, col); canvas->drawFastVLine(x0 + 1, y0, len, col);
  // Верх-право
  canvas->drawFastHLine(x1 - len + 1, y0, len, col); canvas->drawFastVLine(x1, y0, len, col);
  canvas->drawFastHLine(x1 - len + 1, y0 + 1, len, col); canvas->drawFastVLine(x1 - 1, y0, len, col);
  // Низ-лево
  canvas->drawFastHLine(x0, y1, len, col); canvas->drawFastVLine(x0, y1 - len + 1, len, col);
  canvas->drawFastHLine(x0, y1 - 1, len, col); canvas->drawFastVLine(x0 + 1, y1 - len + 1, len, col);
  // Низ-право
  canvas->drawFastHLine(x1 - len + 1, y1, len, col); canvas->drawFastVLine(x1, y1 - len + 1, len, col);
  canvas->drawFastHLine(x1 - len + 1, y1 - 1, len, col); canvas->drawFastVLine(x1 - 1, y1 - len + 1, len, col);
}

static void drawBootFrame(float phase, int progressPct, const char* statusText,
                          int stPsram, int stSd, int stLora, int stNfc) {
  canvas->fillScreen(COL_BG);

  // Тонкая сетка на фоне
  for (int x = 20; x < SCREEN_W; x += 28) canvas->drawFastVLine(x, 12, SCREEN_H - 24, 0x0904);
  for (int y = 20; y < SCREEN_H; y += 28) canvas->drawFastHLine(12, y, SCREEN_W - 24, 0x0904);

  // Сходящиеся угловые скобки прицела
  int pad = (phase < 1.0f) ? (int)(36 - phase * 26) : 10;
  drawCornerBrackets(pad, 18, COL_ACCENT);

  // Живая радиоволна (осциллограмма сверху)
  int cy = 48;
  float amp = (phase < 1.0f) ? (14.0f * phase) : 11.0f;
  int prevY = cy;
  for (int x = 22; x < SCREEN_W - 22; x += 3) {
    float t = (x - 22) * 0.065f - phase * 5.2f;
    float env = sinf((float)(x - 22) / (SCREEN_W - 44) * 3.14159f);
    int y = cy + (int)(sinf(t) * cosf(t * 0.37f) * amp * env);
    if (x > 22) canvas->drawLine(x - 3, prevY, x, y, COL_ACCENT);
    prevY = y;
  }

  // Пульсирующая антенна-эмблема по центру
  int cx = SCREEN_W / 2;
  int iy = 48;
  canvas->fillCircle(cx, iy, 4, COL_GREEN);
  int r1 = 8 + ((int)(phase * 14) % 10);
  int r2 = 14 + ((int)(phase * 14) % 10);
  canvas->drawCircle(cx, iy, r1, COL_ACCENT);
  if (phase > 0.35f) canvas->drawCircle(cx, iy, r2, 0x132B);

  // Появление логотипа dESPerado OS
  const char* fullLogo = "dESPerado";
  int chars = (phase < 0.9f) ? max(1, (int)(phase / 0.9f * 9.0f)) : 9;
  String subLogo = String(fullLogo).substring(0, chars);
  uiTextCenter(106, subLogo, COL_TEXT, u8g2_font_10x20_t_cyrillic);

  // Бегущая световая линия под логотипом
  int lineW = (phase < 1.0f) ? (int)(170 * phase) : 170;
  canvas->fillRect((SCREEN_W - lineW) / 2, 114, lineW, 2, COL_ACCENT);

  if (phase >= 0.7f) {
    uiTextCenter(133, String("OS v") + FW_VERSION + " · LoRa · NFC · WiFi · IR", COL_MUTED, u8g2_font_6x13_t_cyrillic);
  }

  // 4 индикатора чипов: [PSRAM] [SD] [LoRa] [NFC]
  if (progressPct > 0) {
    const char* labels[4] = { "PSRAM", "SD", "LoRa", "NFC" };
    int states[4] = { stPsram, stSd, stLora, stNfc }; // 0=wait, 1=OK, -1=warn/err
    int px = 18;
    for (int i = 0; i < 4; i++) {
      uint16_t bc = states[i] == 1 ? COL_GREEN : (states[i] == -1 ? COL_YELLOW : COL_BORDER);
      uint16_t fc = states[i] == 1 ? COL_GREEN : (states[i] == -1 ? COL_YELLOW : COL_MUTED);
      canvas->fillRoundRect(px, 150, 56, 20, 4, COL_CARD);
      canvas->drawRoundRect(px, 150, 56, 20, 4, bc);
      u8f.setFont(u8g2_font_6x13_t_cyrillic);
      int lw = u8f.getUTF8Width(labels[i]);
      uiText(px + (56 - lw) / 2, 164, labels[i], fc, u8g2_font_6x13_t_cyrillic);
      px += 62;
    }

    // Прогресс-бар загрузки
    canvas->fillRoundRect(18, 180, SCREEN_W - 36, 10, 4, COL_CARD);
    int fillW = (SCREEN_W - 38) * constrain(progressPct, 0, 100) / 100;
    if (fillW > 2) canvas->fillRoundRect(19, 181, fillW, 8, 3, COL_ACCENT);
    uiTextCenter(208, statusText, SAFE_NO_ELECTROLYTICS && progressPct >= 100 ? COL_YELLOW : COL_MUTED,
                 u8g2_font_6x13_t_cyrillic);
  }
  uiFlush();
}

// ============================================================
// Полная инициализация железа + плавная загрузочная анимация
// ============================================================
void hwInitAll() {
  // 1. Программные подтяжки CS в HIGH ДО запуска SPI
  pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
  pinMode(PIN_SD_CS,   OUTPUT); digitalWrite(PIN_SD_CS,   HIGH);
  pinMode(PIN_TFT_CS,  OUTPUT); digitalWrite(PIN_TFT_CS,  HIGH);

  pinMode(PIN_IR_RX, INPUT_PULLUP);
  pinMode(PIN_PN532_IRQ, INPUT_PULLUP);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_AD_KEYS, ADC_11db);
  s_inputTaskStarted = xTaskCreate(inputSampleTask, "ad-keys", 3072, nullptr, 1, nullptr) == pdPASS;

  // 2. Настройки из NVS
  prefs.begin("desperado", false);
  hw.brightness = prefs.getUChar("bright", SAFE_NO_ELECTROLYTICS ? 60 : 80);
  hw.brightness = constrain(hw.brightness, 20, 100);
  uint8_t savedRot = prefs.getUChar("rot_v2", DEFAULT_ROT);
  hw.rotation = (savedRot == 3) ? 3 : 1;
  ScreenCorners savedCorners;
  if (prefs.getBytesLength(SCREEN_CORNERS_KEY) == sizeof(savedCorners.points) &&
      prefs.getBytes(SCREEN_CORNERS_KEY, savedCorners.points, sizeof(savedCorners.points)) ==
        sizeof(savedCorners.points) && savedCorners.isValid()) {
    s_screenCorners = savedCorners;
  }
  Serial.printf("[BOOT] TFT calibration=%s\n", s_screenCorners.isDefault() ? "default" : "saved");

  // 3. Раздельные шины SPI2 и SPI3
  spi2.begin(PIN_SPI2_SCK, PIN_SPI2_MISO, PIN_SPI2_MOSI, -1);
  spi3.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, -1);

  // 4. Экран ST7789v3 + буфер в PSRAM
  Serial.println("[BOOT] Initializing TFT");
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_TFT_BLK, 0);
  ledcWrite(0, 0); // Плавное разгорание подсветки на старте!

  tft.init(240, 280);
  tft.setSPISpeed(24000000);
  tft.setRotation(hw.rotation);

  canvas = new (std::nothrow) PsramCanvas16(SCREEN_W, SCREEN_H);
  if (!canvas || !canvas->getBuffer()) {
    Serial.println("[BOOT] Framebuffer allocation failed");
    ledcWrite(0, 150);
    tft.fillScreen(ST77XX_BLACK);
    tft.setCursor(8, 24);
    tft.setTextColor(ST77XX_RED);
    tft.print("Framebuffer allocation failed");
    return;
  }
  u8f.begin(*canvas);
  Serial.println("[BOOT] TFT initialized, framebuffer=OK");

  // Фаза 1: плавное появление логотипа + разгорание подсветки (14 кадров)
  int targetPwm = (int)hw.brightness * 255 / 100;
  for (int f = 1; f <= 14; f++) {
    float ph = f / 14.0f;
    ledcWrite(0, (uint8_t)(targetPwm * ph));
    drawBootFrame(ph, 0, "", 0, 0, 0, 0);
    delay(28);
  }

  // Фаза 2: реальная проверка железа с живыми индикаторами
  int stPsram = psramFound() ? 1 : -1;
  drawBootFrame(1.15f, 25, "Проверка PSRAM 8 МБ...", stPsram, 0, 0, 0);
  delay(140);

  Serial.println("[BOOT] Mounting microSD");
  sdMount();
  int stSd = hw.sdReady ? 1 : -1;
  drawBootFrame(1.35f, 50, hw.sdReady ? "microSD готова" : "microSD не вставлена", stPsram, stSd, 0, 0);
  delay(140);

  Serial.printf("[BOOT] microSD=%s, checking SX1276\n", hw.sdReady ? "ready" : "unavailable");
  pinMode(PIN_LORA_RST, OUTPUT);
  pinMode(PIN_LORA_DIO0, INPUT);
  pinMode(PIN_LORA_DIO1, INPUT);
  digitalWrite(PIN_LORA_RST, LOW);  delay(10);
  digitalWrite(PIN_LORA_RST, HIGH); delay(20);
  hw.sxVersion = sx1276ReadRegRaw(0x42);
  hw.sx1276Ready = (hw.sxVersion == 0x12);
  sx1276HardwareSleep();
  int stLora = hw.sx1276Ready ? 1 : -1;
  drawBootFrame(1.60f, 75, hw.sx1276Ready ? "SX1276 868 МГц OK (SLEEP)" : "SX1276 не найден", stPsram, stSd, stLora, 0);
  delay(140);

  Serial.printf("[BOOT] SX1276=%s, checking PN532\n", hw.sx1276Ready ? "ready" : "unavailable");
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  Wire.beginTransmission(0x24);
  hw.pn532Ready = (Wire.endTransmission() == 0);
  pn532RfOff();
  int stNfc = hw.pn532Ready ? 1 : -1;
  WiFi.persistent(false);
  WiFi.mode(WIFI_OFF);
  Serial.printf("[BOOT] PN532=%s\n", hw.pn532Ready ? "ready" : "unavailable");

  const char* doneMsg = SAFE_NO_ELECTROLYTICS ? "Режим SAFE" : "Режим FULL";
  drawBootFrame(1.85f, 100, doneMsg, stPsram, stSd, stLora, stNfc);
  delay(380);
}
