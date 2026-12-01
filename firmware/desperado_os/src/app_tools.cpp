#include "apps.h"
#include "hw_core.h"
#include <WiFi.h>
#include <esp_system.h>

// ============================================================
// Инструменты + Менеджер файлов microSD (в стиле Flipper/Bruce)
// ============================================================

static void viewTextFile(const String& fullPath, const String& title) {
  String txt = sdReadFile(fullPath, 3072);
  if (txt.length() == 0) { uiToast("Файл пуст", title.c_str(), COL_YELLOW, 900); return; }

  std::vector<String> lines;
  int pos = 0;
  while (pos < (int)txt.length()) {
    int nl = txt.indexOf('\n', pos);
    if (nl < 0) nl = txt.length();
    String ln = txt.substring(pos, nl);
    ln.replace("\r", "");
    String part = utf8Clip(ln, 42);
    while (part.length() < ln.length()) {
      lines.push_back(part);
      ln.remove(0, part.length());
      part = utf8Clip(ln, 42);
    }
    lines.push_back(ln);
    pos = nl + 1;
  }

  int sc = 0;
  const int vis = 10;
  while (true) {
    uiBegin(title, COL_GREEN);
    for (int i = 0; i < vis && (sc + i) < (int)lines.size(); i++) {
      uiText(6, 44 + i * 17, lines[sc + i], COL_TEXT);
    }
    uiFooter("▲▼ Стр " + String(sc + 1) + "/" + String(lines.size()) + " · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP && sc > 0) sc--;
    else if (k == KEY_DOWN && sc + vis < (int)lines.size()) sc++;
    else if (k == KEY_LEFT) break;
    delay(15);
  }
}

static void browseFolder(const char* dirPath, const char* title) {
  auto files = sdListFiles(dirPath);
  if (files.empty()) { uiToast("Папка пуста", dirPath, COL_YELLOW, 1100); return; }
  int sel = 0;
  while (!files.empty()) {
    if (sel >= (int)files.size()) sel = (int)files.size() - 1;
    uiBegin(title, COL_GREEN);
    std::vector<const char*> ptrs;
    for (auto& f : files) ptrs.push_back(f.c_str());
    uiDrawMenuList(ptrs.data(), (int)ptrs.size(), sel, 36, 26);
    uiFooter("OK Читать · ► Удалить · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel - 1 + (int)files.size()) % (int)files.size();
    else if (k == KEY_DOWN) sel = (sel + 1) % (int)files.size();
    else if (k == KEY_LEFT) break;
    else if (k == KEY_RIGHT) {
      if (uiConfirm("Удалить файл?", files[sel].c_str())) {
        sdDeleteFile(String(dirPath) + "/" + files[sel]);
        files = sdListFiles(dirPath);
      }
    } else if (k == KEY_OK) {
      inputWaitRelease();
      viewTextFile(String(dirPath) + "/" + files[sel], files[sel]);
      inputWaitRelease();
    }
    delay(15);
  }
}

static void toolFileManager() {
  if (!hw.sdReady && !sdMount()) { uiToast("microSD не найдена", "Вставь карту FAT32", COL_RED, 1400); return; }
  const char* folders[] = {
    "Логи LoRa (/lora)",
    "Метки NFC (/nfc)",
    "Сканы Wi-Fi и BLE (/wifi)",
    "ИК-пульты (/ir)",
    "Заметки и пароли (/notes)"
  };
  const char* paths[] = { DIR_LORA, DIR_NFC, DIR_WIFI, DIR_IR, DIR_NOTES };

  digitalWrite(PIN_TFT_CS, HIGH);
  uint64_t totalMB = SD.totalBytes() / (1024ULL * 1024ULL);
  uint64_t usedMB  = SD.usedBytes() / (1024ULL * 1024ULL);
  digitalWrite(PIN_SD_CS, HIGH);

  int sel = 0;
  while (true) {
    uiBegin("Файлы microSD", COL_GREEN);
    uiDrawMenuList(folders, 5, sel, 34, 28);
    uiText(10, 196, "Карта: " + String((uint32_t)totalMB) + " МБ · Занято: " + String((uint32_t)usedMB) + " МБ", COL_MUTED);
    uiFooter("▲▼ Папка · OK Открыть · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel + 4) % 5;
    else if (k == KEY_DOWN) sel = (sel + 1) % 5;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK || k == KEY_RIGHT) {
      inputWaitRelease();
      browseFolder(paths[sel], folders[sel]);
      inputWaitRelease();
    }
    delay(15);
  }
}

// Новая заметка на microSD через экранную клавиатуру!
static void toolCreateNote() {
  String name = "note";
  if (!uiKeyboard("Имя заметки (латиница)", name, 18, false)) return;
  String body = "";
  if (!uiKeyboard("Текст заметки", body, 80, false) || body.length() == 0) return;
  String clean = sanitizeFileName(name);
  String fn = sdNextFileName(DIR_NOTES, clean.isEmpty() ? "note" : clean.c_str(), "txt", !clean.isEmpty());
  if (sdWriteFile(fn, body + "\n")) uiToast("Заметка сохранена!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
  else uiToast("Ошибка SD", "Нет карты", COL_RED, 1100);
}

// Криптостойкий генератор паролей (TRNG esp_random())
static String genPassword(int len) {
  const char* alpha = "abcdefghijkmnopqrstuvwxyzABCDEFGHJKLMNPQRSTUVWXYZ23456789!@#$%&*_-";
  const uint32_t alen = strlen(alpha);
  const uint32_t limit = UINT32_MAX - UINT32_MAX % alen;
  const bool startRadio = WiFi.getMode() == WIFI_OFF;
  if (startRadio && !WiFi.mode(WIFI_STA)) return "";
  String out;
  for (int i = 0; i < len; i++) {
    uint32_t sample;
    do { sample = esp_random(); } while (sample >= limit);
    out += alpha[sample % alen];
  }
  if (startRadio) WiFi.mode(WIFI_OFF);
  return out;
}

static void toolPassGen() {
  const int lens[4] = { 8, 12, 16, 20 };
  int lIdx = 2;
  String pwd = genPassword(lens[lIdx]);

  while (true) {
    if (pwd.isEmpty()) { uiToast("Ошибка генератора", "Wi-Fi недоступен для ГСЧ", COL_RED, 1100); return; }
    uiBegin("Генератор паролей (TRNG)", COL_PURPLE);
    canvas->fillRoundRect(10, 40, SCREEN_W - 20, 110, 8, COL_CARD);
    canvas->drawRoundRect(10, 40, SCREEN_W - 20, 110, 8, COL_PURPLE);
    uiText(18, 66, "Длина: " + String(lens[lIdx]) + " симв. (аппаратный TRNG)", COL_MUTED);
    uiTextCenter(108, pwd, COL_GREEN, u8g2_font_9x15_t_cyrillic);
    uiText(14, 174, "OK — новый пароль · ► — сохранить на SD", COL_MUTED);
    uiText(14, 192, "▲▼ — изменить длину (8 / 12 / 16 / 20)", COL_MUTED);
    uiFooter("OK Новый · ► На SD · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_UP || k == KEY_DOWN) {
      lIdx = (lIdx + (k == KEY_UP ? 1 : 3)) % 4;
      pwd = genPassword(lens[lIdx]);
    } else if (k == KEY_OK) {
      pwd = genPassword(lens[lIdx]);
    } else if (k == KEY_RIGHT) {
      String fn = sdNextFileName(DIR_NOTES, "pass", "txt");
      if (sdWriteFile(fn, "PASSWORD=" + pwd + "\n")) uiToast("Сохранено в /notes!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
      else uiToast("Ошибка SD", "Нет карты", COL_RED, 1100);
    }
    delay(15);
  }
}

// Секундомер (перерисовывается только когда идёт или по нажатию!)
static void toolStopwatch() {
  bool running = false;
  unsigned long accMs = 0, startMs = 0;
  String lapStr = "—";
  bool dirty = true;

  while (true) {
    if (dirty || running) {
      dirty = false;
      unsigned long cur = accMs + (running ? (millis() - startMs) : 0);
      uint32_t mins = cur / 60000;
      uint32_t secs = (cur / 1000) % 60;
      uint32_t tenths = (cur / 100) % 10;
      char buf[24];
      snprintf(buf, sizeof(buf), "%02lu:%02lu.%lu", (unsigned long)mins, (unsigned long)secs, (unsigned long)tenths);

      uiBegin("Секундомер", COL_PURPLE);
      canvas->fillRoundRect(16, 44, SCREEN_W - 32, 92, 10, COL_CARD);
      canvas->drawRoundRect(16, 44, SCREEN_W - 32, 92, 10, running ? COL_GREEN : COL_BORDER);
      uiTextCenter(98, buf, running ? COL_GREEN : COL_TEXT, u8g2_font_10x20_t_cyrillic);
      uiTextCenter(162, "Отсечка: " + lapStr, COL_ACCENT);
      uiFooter("OK Старт/Пауза · ► Круг · ▲ Сброс · ◀ Выход");
      uiFlush();
    }

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_OK) {
      if (running) { accMs += millis() - startMs; running = false; }
      else { startMs = millis(); running = true; }
      dirty = true;
    } else if (k == KEY_RIGHT) {
      unsigned long cur = accMs + (running ? (millis() - startMs) : 0);
      char buf[24];
      snprintf(buf, sizeof(buf), "%02lu:%02lu.%lu", (unsigned long)(cur/60000), (unsigned long)((cur/1000)%60), (unsigned long)((cur/100)%10));
      lapStr = String(buf);
      dirty = true;
    } else if (k == KEY_UP) {
      running = false; accMs = 0; lapStr = "—";
      dirty = true;
    }
    delay(running ? 45 : 20);
  }
}

static void toolFlashlight() {
  uint8_t prevBright = hw.brightness;
  uiSetBrightness(100);
  uint16_t colors[4] = { 0xFFFF, COL_RED, COL_GREEN, COL_ACCENT };
  int ci = 0;
  while (true) {
    canvas->fillScreen(colors[ci]);
    uiTextCenter(124, "OK Цвет · ◀ Выход", 0x0000, u8g2_font_6x13B_t_cyrillic);
    uiFlush();
    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_OK || k == KEY_RIGHT) ci = (ci + 1) % 4;
    delay(25);
  }
  uiSetBrightness(prevBright);
}

void appToolsRun() {
  const char* items[] = {
    "Менеджер файлов microSD",
    "Новая заметка (клавиатура)",
    "Генератор паролей (TRNG)",
    "Секундомер",
    "Фонарик (экран 100%)"
  };
  int sel = 0;
  while (true) {
    uiBegin("Файлы и Инструменты", COL_PURPLE);
    uiDrawMenuList(items, 5, sel, 34, 28);
    uiFooter("▲▼ Выбор · OK Вход · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel + 4) % 5;
    else if (k == KEY_DOWN) sel = (sel + 1) % 5;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK || k == KEY_RIGHT) {
      inputWaitRelease();
      if (sel == 0) toolFileManager();
      else if (sel == 1) toolCreateNote();
      else if (sel == 2) toolPassGen();
      else if (sel == 3) toolStopwatch();
      else if (sel == 4) toolFlashlight();
      inputWaitRelease();
    }
    delay(15);
  }
}
