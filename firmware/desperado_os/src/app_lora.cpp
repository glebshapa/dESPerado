#include "apps.h"
#include "hw_core.h"
#include "ui_menu.h"
#include <RadioLib.h>
#include "../../meshtastic/desperado/slot_identity.h"

static Module s_loraMod(PIN_LORA_CS, PIN_LORA_DIO0, PIN_LORA_RST, PIN_LORA_DIO1,
                        spi3, SPISettings(2000000, MSBFIRST, SPI_MODE0));
static SX1276 s_radio(&s_loraMod);
static volatile bool s_rxDone = false;

static IRAM_ATTR void onLoraPacket() {
  s_rxDone = true;
}

struct LoRaPreset {
  const char* name;
  float freq;
  float bw;
  uint8_t sf;
  uint8_t cr;
  uint8_t sync;
  uint16_t preamble;
};

static const LoRaPreset PRESETS[] = {
  { "Meshtastic EU868", 869.525f, 250.0f, 11, 5, 0x2B, 16 },
  { "Чат/Тест 868.1",   868.100f, 125.0f,  7, 5, 0x12,  8 },
  { "Канал 868.3 SF9",  868.300f, 125.0f,  9, 5, 0x12,  8 },
  { "Дальний 868.5",    868.500f, 125.0f, 12, 5, 0x12,  8 }
};
static const int PRESET_COUNT = sizeof(PRESETS) / sizeof(PRESETS[0]);


static bool loraApplyPreset(int idx, int8_t txPower) {
  if (txPower > LORA_MAX_TX_DBM) txPower = LORA_MAX_TX_DBM;
  const auto& p = PRESETS[idx];
  int state = s_radio.begin(p.freq, p.bw, p.sf, p.cr, p.sync, txPower, p.preamble);
  if (state != RADIOLIB_ERR_NONE) return false;
  if (s_radio.setCRC(true) != RADIOLIB_ERR_NONE) return false;
  hw.loraActive = true;
  return true;
}

static void addChatLine(std::vector<String>& history, const String& line) {
  if (history.size() >= 30) history.erase(history.begin());
  history.push_back(line);
}

// 1. Чат / Мессенджер LoRa (RX + отправка текста с экранной клавиатуры!)
static void loraChat() {
  static int preset = 1;
  int8_t txPwr = 2;
  if (!loraApplyPreset(preset, txPwr)) {
    uiToast("Ошибка SX1276", "Нет связи по SPI3", COL_RED);
    return;
  }
  s_rxDone = false;
  s_radio.setPacketReceivedAction(onLoraPacket);
  s_radio.startReceive();

  std::vector<String> history;
  history.push_back("Канал: " + String(PRESETS[preset].name));
  bool dirty = true;

  while (true) {
    if (s_rxDone) {
      s_rxDone = false;
      uint8_t buf[256];
      size_t len = s_radio.getPacketLength();
      len = min(len, sizeof(buf) - 1);
      if (len > 0 && s_radio.readData(buf, len) == RADIOLIB_ERR_NONE) {
        buf[len] = 0;
        String txt;
        for (size_t i = 0; i < len; i++) {
          uint8_t c = buf[i];
          txt += (c >= 32) ? (char)c : '.';
        }
        String line = "RX(" + String(s_radio.getRSSI(), 0) + "): " + txt;
        addChatLine(history, line);
        sdAppendFile(String(DIR_LORA) + "/chat.txt", String(millis()/1000) + "s|" + line);
        dirty = true;
      }
      s_radio.startReceive();
    }

    if (dirty) {
      dirty = false;
      uiBegin("LoRa Чат · +" + String(txPwr) + " dBm", COL_ORANGE);
      canvas->fillRoundRect(6, 33, SCREEN_W - 12, 182, 6, COL_CARD);
      canvas->drawRoundRect(6, 33, SCREEN_W - 12, 182, 6, COL_BORDER);
      int vis = 10;
      int start = max(0, (int)history.size() - vis);
      for (int i = 0; i < vis && (start + i) < (int)history.size(); i++) {
        String s = history[start + i];
        uint16_t c = s.startsWith("TX:") ? COL_ACCENT : (s.startsWith("RX") ? COL_GREEN : COL_MUTED);
        uiText(12, 48 + i * 17, utf8Clip(s, 29), c);
      }
      uiFooter("OK Текст  ► Пресет  ◀ Выход");
      uiFlush();
    }

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_RIGHT) {
      const int nextPreset = 1 + preset % (PRESET_COUNT - 1);
      s_radio.clearPacketReceivedAction();
      if (!loraApplyPreset(nextPreset, txPwr)) {
        uiToast("Ошибка смены пресета", "", COL_RED, 1100);
        break;
      }
      preset = nextPreset;
      s_rxDone = false;
      s_radio.setPacketReceivedAction(onLoraPacket);
      s_radio.startReceive();
      addChatLine(history, "Канал: " + String(PRESETS[preset].name));
      dirty = true;
    } else if (!SAFE_NO_ELECTROLYTICS && (k == KEY_UP || k == KEY_DOWN)) {
      const int8_t nextPower = constrain(txPwr + (k == KEY_UP ? 2 : -2), 2, LORA_MAX_TX_DBM);
      if (s_radio.setOutputPower(nextPower) == RADIOLIB_ERR_NONE) txPwr = nextPower;
      else uiToast("Ошибка настройки мощности", "", COL_RED, 1000);
      dirty = true;
    } else if (k == KEY_OK) {
      String msg = "";
      if (uiKeyboard("Сообщение LoRa", msg, 48, false) && msg.length() > 0) {
        s_radio.clearPacketReceivedAction();
        uiToast("Передача LoRa...", "TX +" + String(txPwr) + " dBm", COL_ORANGE, 180);
        int st = s_radio.transmit(msg);
        if (st == RADIOLIB_ERR_NONE) {
          String line = "TX: " + msg;
          addChatLine(history, line);
          sdAppendFile(String(DIR_LORA) + "/chat.txt", String(millis()/1000) + "s|" + line);
        } else {
          uiToast("Ошибка TX", "Код: " + String(st), COL_RED, 900);
        }
        s_rxDone = false;
        s_radio.setPacketReceivedAction(onLoraPacket);
        s_radio.startReceive();
      }
      dirty = true;
    }
    delay(15);
  }
  s_radio.clearPacketReceivedAction();
  s_radio.sleep();
  hw.loraActive = false;
}

// 2. Монитор эфира / Meshtastic RX (HEX + ASCII + RSSI + SNR)
static void loraRxMonitor() {
  static int preset = 0;
  if (!loraApplyPreset(preset, LORA_MAX_TX_DBM)) {
    uiToast("Ошибка SX1276", "Проверь SPI3", COL_RED);
    return;
  }
  s_rxDone = false;
  s_radio.setPacketReceivedAction(onLoraPacket);
  s_radio.startReceive();

  uint32_t pktCount = 0;
  float lastRssi = 0, lastSnr = 0, liveNoise = -120;
  String lastHex = "", lastAscii = "";
  unsigned long lastPoll = 0;

  while (true) {
    if (s_rxDone) {
      s_rxDone = false;
      uint8_t buf[64];
      size_t len = s_radio.getPacketLength();
      len = min(len, sizeof(buf));
      if (len > 0 && s_radio.readData(buf, len) == RADIOLIB_ERR_NONE) {
        pktCount++;
        lastRssi = s_radio.getRSSI();
        lastSnr = s_radio.getSNR();
        lastHex = ""; lastAscii = "";
        for (size_t i = 0; i < min(len, (size_t)20); i++) {
          char h[4]; snprintf(h, sizeof(h), "%02X ", buf[i]);
          lastHex += h;
          lastAscii += (buf[i] >= 32 && buf[i] <= 126) ? (char)buf[i] : '.';
        }
        sdAppendFile(String(DIR_LORA) + "/rx_log.txt",
                     String(millis()/1000) + "s|" + PRESETS[preset].name +
                     "|RSSI=" + String(lastRssi, 1) + "|SNR=" + String(lastSnr, 1) +
                     "|HEX=" + lastHex + "|TXT=" + lastAscii);
      }
      s_radio.startReceive();
    }

    if (millis() - lastPoll > 380) {
      lastPoll = millis();
      liveNoise = s_radio.getRSSI(false);

      uiBegin("LoRa · Монитор RX", COL_ORANGE);
      const auto& p = PRESETS[preset];
      canvas->fillRoundRect(8, 34, SCREEN_W - 16, 42, 6, COL_CARD);
      canvas->drawRoundRect(8, 34, SCREEN_W - 16, 42, 6, COL_BORDER);
      uiText(14, 49, String(p.name) + " " + String(p.freq, 3), COL_ORANGE, UI_FONT);
      uiText(14, 67, "BW" + String((int)p.bw) + " SF" + String(p.sf) + " · шум " + String(liveNoise, 0) + " dBm", COL_MUTED);

      canvas->fillRoundRect(8, 82, SCREEN_W - 16, 130, 6, COL_CARD);
      canvas->drawRoundRect(8, 82, SCREEN_W - 16, 130, 6, COL_BORDER);
      uiText(14, 100, "Принято пакетов: " + String(pktCount), COL_GREEN, UI_FONT);
      if (pktCount > 0) {
        uiText(14, 120, "RSSI: " + String(lastRssi, 1) + " dBm   SNR: " + String(lastSnr, 1) + " dB", COL_YELLOW);
        uiText(14, 141, lastHex.substring(0, 27), COL_TEXT);
        if (lastHex.length() > 27) uiText(14, 158, lastHex.substring(27, 54), COL_TEXT);
        uiText(14, 175, lastHex.substring(54), COL_TEXT);
        uiText(14, 198, "TXT: " + lastAscii, COL_ACCENT);
      } else {
        uiTextCenter(148, "Слушаю эфир 868 МГц...", COL_MUTED, UI_FONT);
        uiTextCenter(168, "Все пакеты пишутся на microSD", COL_MUTED);
      }
      uiFooter("▲▼ Пресет · ◀ Выход");
      uiFlush();
    }

    KeyId k = inputPoll();
    if (k == KEY_UP || k == KEY_DOWN) {
      const int nextPreset = (preset + (k == KEY_DOWN ? 1 : PRESET_COUNT - 1)) % PRESET_COUNT;
      s_radio.clearPacketReceivedAction();
      if (!loraApplyPreset(nextPreset, LORA_MAX_TX_DBM)) {
        uiToast("Ошибка смены пресета", "", COL_RED, 1100);
        break;
      }
      preset = nextPreset;
      s_rxDone = false;
      s_radio.setPacketReceivedAction(onLoraPacket);
      s_radio.startReceive();
      pktCount = 0;
      lastHex = lastAscii = "";
      lastPoll = 0;
    } else if (k == KEY_LEFT) break;
    delay(15);
  }
  s_radio.clearPacketReceivedAction();
  s_radio.sleep();
  hw.loraActive = false;
}

// 3. Спектроанализатор 863–870 МГц (широкий 280x240, фикс standby() перед сменой частоты!)
static void loraSpectrum() {
  if (!loraApplyPreset(1, LORA_MAX_TX_DBM)) {
    uiToast("Ошибка SX1276", "Нет связи по SPI3", COL_RED);
    return;
  }
  const int BINS = 15; // 863.0 .. 870.0 МГц шаг 0.5 МГц
  float rssiVals[BINS], peakVals[BINS];
  for (int i = 0; i < BINS; i++) { rssiVals[i] = -125; peakVals[i] = -125; }

  while (true) {
    float maxRssi = -130, maxFreq = 863.0f;
    for (int i = 0; i < BINS; i++) {
      float f = 863.0f + i * 0.5f;
      s_radio.standby();
      s_radio.setFrequency(f);
      s_radio.startReceive();
      delay(5);
      float r = s_radio.getRSSI(false);
      rssiVals[i] = r;
      peakVals[i] = (r > peakVals[i]) ? r : (peakVals[i] * 0.95f + r * 0.05f);
      if (r > maxRssi) { maxRssi = r; maxFreq = f; }

      KeyId k = inputPoll();
      if (k == KEY_LEFT) { s_radio.sleep(); hw.loraActive = false; return; }
      if (k == KEY_OK) { for (int j = 0; j < BINS; j++) peakVals[j] = -125; }
    }

    uiBegin("LoRa · Спектр 863–870 МГц", COL_ORANGE);
    uiText(8, 44, "Пик: " + String(maxFreq, 1) + " МГц (" + String(maxRssi, 0) + " dBm)", COL_YELLOW);

    int gx = 10, gy = 52, gw = 260, gh = 142;
    canvas->fillRect(gx, gy, gw, gh, COL_CARD);
    canvas->drawRect(gx, gy, gw, gh, COL_BORDER);
    for (int lvl = -120; lvl <= -40; lvl += 20) {
      int y = gy + gh - map(lvl, -130, -30, 0, gh);
      canvas->drawFastHLine(gx + 1, y, gw - 2, 0x2124);
    }
    int bw = gw / BINS;
    for (int i = 0; i < BINS; i++) {
      int hCur = constrain(map((int)rssiVals[i], -130, -30, 2, gh - 4), 2, gh - 4);
      int hPk  = constrain(map((int)peakVals[i], -130, -30, 2, gh - 4), 2, gh - 4);
      int bx = gx + 4 + i * bw;
      uint16_t col = (rssiVals[i] > -80) ? COL_RED : (rssiVals[i] > -100 ? COL_YELLOW : COL_GREEN);
      canvas->fillRect(bx, gy + gh - hCur, bw - 3, hCur, col);
      canvas->drawFastHLine(bx, gy + gh - hPk, bw - 3, COL_ACCENT);
    }
    uiText(10, 209, "863.0", COL_MUTED);
    uiText(122, 209, "866.5", COL_MUTED);
    uiText(207, 209, "870 МГц", COL_MUTED);
    uiFooter("OK Сброс пиков · ◀ Выход");
    uiFlush();
  }
}

// 4. Поиск маяка / Трекер сигнала RSSI на выбранной частоте (только RX!)
static void loraSignalTracker() {
  static int preset = 0;
  if (!loraApplyPreset(preset, LORA_MAX_TX_DBM)) {
    uiToast("Ошибка SX1276", "Нет связи по SPI3", COL_RED);
    return;
  }
  s_radio.startReceive();
  const int HIST = 64;
  float hist[HIST];
  for (int i = 0; i < HIST; i++) hist[i] = -125;
  int head = 0;

  while (true) {
    float r = s_radio.getRSSI(false);
    hist[head] = r;
    head = (head + 1) % HIST;

    uiBegin("LoRa · Поиск сигнала", COL_ORANGE);
    const auto& p = PRESETS[preset];
    uiText(10, 44, String(p.name) + " · " + String(p.freq, 3) + " МГц", COL_MUTED);
    uint16_t rc = r > -70 ? COL_GREEN : (r > -95 ? COL_YELLOW : COL_ACCENT);
    uiText(10, 74, String(r, 0) + " dBm", rc, u8g2_font_10x20_t_cyrillic);

    // Горизонтальная шкала
    int barW = constrain(map((int)r, -125, -35, 4, 150), 4, 150);
    canvas->fillRoundRect(116, 56, 154, 20, 4, COL_CARD);
    canvas->fillRoundRect(118, 58, barW, 16, 3, rc);

    // Бегущий график истории RSSI
    int gx = 10, gy = 88, gw = 260, gh = 120;
    canvas->fillRect(gx, gy, gw, gh, COL_CARD);
    canvas->drawRect(gx, gy, gw, gh, COL_BORDER);
    for (int i = 1; i < HIST; i++) {
      int idx0 = (head + i - 1) % HIST;
      int idx1 = (head + i) % HIST;
      int x0 = gx + (i - 1) * gw / (HIST - 1);
      int x1 = gx + i * gw / (HIST - 1);
      int y0 = gy + gh - constrain(map((int)hist[idx0], -130, -30, 3, gh - 3), 3, gh - 3);
      int y1 = gy + gh - constrain(map((int)hist[idx1], -130, -30, 3, gh - 3), 3, gh - 3);
      canvas->drawLine(x0, y0, x1, y1, COL_ORANGE);
    }
    uiFooter("▲▼ Пресет частоты · ◀ Выход");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_UP || k == KEY_DOWN) {
      const int nextPreset = (preset + (k == KEY_DOWN ? 1 : PRESET_COUNT - 1)) % PRESET_COUNT;
      if (!loraApplyPreset(nextPreset, LORA_MAX_TX_DBM)) {
        uiToast("Ошибка смены пресета", "", COL_RED, 1100);
        break;
      }
      preset = nextPreset;
      s_radio.startReceive();
    }
    delay(60);
  }
  s_radio.sleep();
  hw.loraActive = false;
}

static void meshBoot() {
  if (SAFE_NO_ELECTROLYTICS) {
    uiToast("Сборка SAFE", "Для узла нужна сборка FULL", COL_YELLOW);
    return;
  }
  const auto slot = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, nullptr);
  if (!slotHasIdentity(slot, MESH_ID)) {
    uiToast("Обнови образ Meshtastic", "Установи mesh.bin из релиза", COL_YELLOW, 2200);
    return;
  }
  uiBegin("Узел Meshtastic", COL_ORANGE);
  uiTextCenter(72, "Телефон: приложение Meshtastic");
  uiTextCenter(102, "Связь по Bluetooth LE", COL_ACCENT);
  uiTextCenter(142, "Выход: держи ◀ две секунды", COL_YELLOW);
  uiTextCenter(169, "После сброса — dESPerado");
  uiFooter("OK Запустить · ◀ Отмена");
  uiFlush();
  for (;;) {
    KeyId key = inputPoll();
    if (key == KEY_LEFT) return;
    if (key == KEY_OK) break;
    delay(12);
  }
  if (esp_ota_set_boot_partition(slot) == ESP_OK) ESP.restart();
  uiToast("Ошибка образа Meshtastic", "Проверь прошивку раздела", COL_RED);
}

void appLoRaRun() {
  if (!hw.sx1276Ready) {
    uiToast("SX1276 не найден", "Проверь SPI3 (0x42!=0x12)", COL_RED, 1600);
    return;
  }
  const MenuItem items[] = {
    {"Узел Meshtastic", MenuIcon::Radio, "Mesh · телефон по BLE"},
    {"Чат LoRa", MenuIcon::Chat, SAFE_NO_ELECTROLYTICS ? "TX/RX · до +2 dBm" : "TX/RX · до +20 dBm"},
    {"Монитор Meshtastic", MenuIcon::Receive, "Приём LoRa · HEX и ASCII"},
    {"Спектроанализатор", MenuIcon::Spectrum, "Диапазон 863–870 МГц"},
    {"Поиск сигнала", MenuIcon::Target, "График RSSI"}
  };
  int sel = 0;
  while (true) {
    if (uiChooseMenu("LoRa 868 МГц", COL_ORANGE, items, sel) == KEY_LEFT) break;
    inputWaitRelease();
    if (sel == 0) meshBoot();
    else if (sel == 1) loraChat();
    else if (sel == 2) loraRxMonitor();
    else if (sel == 3) loraSpectrum();
    else if (sel == 4) loraSignalTracker();
    s_radio.sleep();
    hw.loraActive = false;
    inputWaitRelease();
  }
}
