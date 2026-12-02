#include "apps.h"
#include "hw_core.h"
#include "ui_menu.h"
#include "../../common/pn532_uid.h"

static Adafruit_PN532 s_nfc(PIN_PN532_IRQ, -1, &Wire);
static bool s_nfcInited = false;

static bool nfcEnsureInit() {
  if (!s_nfcInited) {
    if (!s_nfc.begin()) return false;
    uint32_t v = s_nfc.getFirmwareVersion();
    if (!v) return false;
    hw.pnVersion = v;
    hw.pn532Ready = true;
    s_nfcInited = true;
  }
  return configurePn532Polling(s_nfc, Wire);
}

static String formatUid(const uint8_t* uid, uint8_t len) {
  String s;
  for (uint8_t i = 0; i < len; i++) {
    if (i) s += ":";
    char b[4]; snprintf(b, sizeof(b), "%02X", uid[i]);
    s += b;
  }
  return s;
}

// Первый короткий NDEF Text или URI из пользовательской области NTAG.
static String tryParseNdefNtag() {
  uint8_t bytes[64];
  size_t size = 0;
  for (uint8_t page = 4; size < sizeof(bytes); ++page) {
    if (!s_nfc.ntag2xx_ReadPage(page, bytes + size)) break;
    size += 4;
  }
  for (size_t pos = 0; pos < size;) {
    const uint8_t tag = bytes[pos++];
    if (tag == 0x00) continue;
    if (tag == 0xfe || pos >= size) break;
    size_t length = bytes[pos++];
    if (length == 0xff) {
      if (size - pos < 2) break;
      length = (size_t(bytes[pos]) << 8) | bytes[pos + 1];
      pos += 2;
    }
    if (length > size - pos) break;
    if (tag == 0x03) {
      if (length < 5 || (bytes[pos] & 0x3f) != 0x11 || bytes[pos + 1] != 1) return "";
      const size_t payload = bytes[pos + 2];
      if (payload < 2 || payload > length - 4) return "";
      const uint8_t* body = bytes + pos + 4;
      const uint8_t type = bytes[pos + 3];
      if (type == 'T') {
        const size_t start = 1U + (body[0] & 0x3f);
        if ((body[0] & 0x80) || start >= payload) return "";
        String text = "TXT: ";
        for (size_t i = start; i < payload; ++i) text += char(body[i]);
        return text;
      }
      if (type == 'U') {
        const char* prefixes[] = { "", "http://www.", "https://www.", "http://", "https://" };
        String url = "URL: ";
        if (body[0] < sizeof(prefixes) / sizeof(prefixes[0])) url += prefixes[body[0]];
        for (size_t i = 1; i < payload; ++i) url += char(body[i]);
        return url;
      }
      return "";
    }
    pos += length;
  }
  return "";
}

// 1. Чтение карты (UID + тип + NDEF + сохранение с именем через клавиатуру!)
static void nfcReadUid() {
  if (!nfcEnsureInit()) {
    uiToast("PN532 не отвечает", "Проверь DIP 1=ON 2=OFF", COL_RED, 1500);
    return;
  }
  String lastUid = "", lastType = "", lastNdef = "";
  uint8_t lastLen = 0;
  unsigned long lastPoll = 0;

  while (true) {
    if (millis() - lastPoll > 320) {
      lastPoll = millis();
      Pn532Tag tag;
      if (readPn532Tag(s_nfc, Wire, tag, 180)) {
        lastUid = formatUid(tag.uid, tag.length);
        lastLen = tag.length;
        lastType = (tag.length == 4) ? "MIFARE Classic / ISO14443A" :
                   (tag.length == 7 && tag.sak == 0) ? "NTAG21x / Ultralight" : "ISO14443A";
        lastNdef = (tag.length == 7 && tag.sak == 0) ? tryParseNdefNtag() : "";
      }

      uiBegin("NFC · Чтение карты", COL_RED);
      canvas->fillRoundRect(8, 34, SCREEN_W - 16, 178, 8, COL_CARD);
      canvas->drawRoundRect(8, 34, SCREEN_W - 16, 178, 8, lastUid.length() ? COL_GREEN : COL_BORDER);
      if (lastUid.length() == 0) {
        uiTextCenter(108, "Поднеси NFC-карту / брелок", COL_TEXT, UI_FONT);
        uiTextCenter(130, "к красной плате PN532 V3", COL_MUTED);
      } else {
        uiText(16, 56, "Метка обнаружена (" + String(lastLen) + " байт)", COL_GREEN, UI_FONT);
        uiText(16, 80, "UID: " + lastUid, COL_ACCENT, UI_FONT);
        uiText(16, 102, "Тип: " + lastType, COL_TEXT);
        if (lastNdef.length() > 0) {
          uiText(16, 128, "NDEF-данные:", COL_YELLOW);
          const String first = utf8Clip(lastNdef, 27);
          uiText(16, 146, first, COL_TEXT);
          uiText(16, 165, utf8Clip(lastNdef.substring(first.length()), 27), COL_TEXT);
        } else {
          uiText(16, 134, "NDEF: нет или защищено", COL_MUTED);
        }
        uiText(16, 198, "PN532 v" + String((hw.pnVersion >> 16) & 0xFF) + "." + String((hw.pnVersion >> 8) & 0xFF), COL_MUTED);
      }
      uiFooter(lastUid.length() ? "OK Сохранить · ◀ Назад" : "Ожидание метки · ◀ Назад");
      uiFlush();
    }

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_OK && lastUid.length() > 0) {
      String name = "tag";
      if (uiKeyboard("Имя метки (латиница)", name, 18, false)) {
        String clean = sanitizeFileName(name);
        String fn = sdNextFileName(DIR_NFC, clean.isEmpty() ? "tag" : clean.c_str(), "txt", !clean.isEmpty());
        String body = "NAME=" + name + "\nUID=" + lastUid + "\nLEN=" + String(lastLen) +
                      "\nTYPE=" + lastType + "\nNDEF=" + lastNdef + "\n";
        if (sdWriteFile(fn, body)) uiToast("Сохранено!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
        else uiToast("Ошибка SD", "Проверь карту", COL_RED, 1100);
      }
      lastPoll = 0;
    }
    delay(15);
  }
  pn532RfOff();
}

// 2. Просмотр страниц NTAG/Ultralight 0..15
static void nfcDumpMemory() {
  if (!nfcEnsureInit()) { uiToast("PN532 не отвечает", "Проверь I2C", COL_RED); return; }
  uiBegin("NFC · Дамп памяти", COL_RED);
  uiTextCenter(108, "Приложи и держи карту...", COL_ACCENT, UI_FONT);
  uiTextCenter(130, "Чтение страниц NTAG / Ultralight", COL_MUTED);
  uiFooter("◀ Отмена");
  uiFlush();

  Pn532Tag tag;
  while (true) {
    if (readPn532Tag(s_nfc, Wire, tag, 180)) break;
    KeyId k = inputPoll();
    if (k == KEY_LEFT) { pn532RfOff(); return; }
    delay(20);
  }

  String uidStr = formatUid(tag.uid, tag.length);
  String dump = "UID: " + uidStr + "\n";
  std::vector<String> lines;
  lines.push_back("UID: " + uidStr);

  if (tag.length == 7 && tag.sak == 0) {
    lines.push_back("Тип: NTAG / Ultralight (стр. 0..15)");
    for (uint8_t p = 0; p < 16; p++) {
      uint8_t d[4];
      if (s_nfc.ntag2xx_ReadPage(p, d)) {
        char asc[5];
        for (int j = 0; j < 4; j++) asc[j] = (d[j] >= 32 && d[j] <= 126) ? (char)d[j] : '.';
        asc[4] = 0;
        char buf[44];
        snprintf(buf, sizeof(buf), "P%02d: %02X %02X %02X %02X  |%s|", p, d[0], d[1], d[2], d[3], asc);
        lines.push_back(buf);
        dump += String(buf) + "\n";
      }
    }
  } else {
    lines.push_back("Доступен только UID этой карты");
  }
  pn532RfOff();

  int sc = 0;
  const int vis = 10;
  while (true) {
    uiBegin("NFC · Дамп (" + String(lines.size()) + " стр)", COL_RED);
    for (int i = 0; i < vis && (sc + i) < (int)lines.size(); i++) {
      uiText(8, 44 + i * 17, lines[sc + i], (i == 0 && sc == 0) ? COL_ACCENT : COL_TEXT);
    }
    uiFooter("▲▼ Листать  OK На SD  ◀");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP && sc > 0) sc--;
    else if (k == KEY_DOWN && sc + vis < (int)lines.size()) sc++;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK) {
      String name = "dump";
      if (uiKeyboard("Имя файла дампа", name, 18, false)) {
        String clean = sanitizeFileName(name);
        String fn = sdNextFileName(DIR_NFC, clean.isEmpty() ? "dump" : clean.c_str(), "txt", !clean.isEmpty());
        if (sdWriteFile(fn, dump)) uiToast("Дамп сохранён!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
        else uiToast("Ошибка SD", "Нет карты", COL_RED, 1100);
      }
    }
    delay(15);
  }
}

// 3. Запись NDEF-текста на чистую NTAG21x-метку с экранной клавиатуры!
static void nfcWriteNdef() {
  if (!nfcEnsureInit()) { uiToast("PN532 не отвечает", "Проверь I2C", COL_RED); return; }
  String text = "dESPerado";
  if (!uiKeyboard("Текст для NTAG21x", text, 32, false) || text.length() == 0) {
    pn532RfOff();
    return;
  }

  uiBegin("NFC · Запись NTAG", COL_RED);
  uiTextCenter(96, "Приложи NTAG21x метку...", COL_YELLOW, UI_FONT);
  uiTextCenter(122, "Запись: " + utf8Clip(text, 28), COL_ACCENT);
  uiFooter("◀ Отмена");
  uiFlush();

  Pn532Tag tag;
  while (true) {
    if (readPn532Tag(s_nfc, Wire, tag, 180)) break;
    KeyId k = inputPoll();
    if (k == KEY_LEFT) { pn532RfOff(); return; }
    delay(20);
  }

  if (tag.length != 7 || tag.sak != 0) {
    pn532RfOff();
    uiToast("Нужна NTAG / Ultralight", "Запись доступна для NTAG", COL_RED, 1500);
    return;
  }

  // Формируем стандартный NDEF Text Record (lang = "ru"), безопасно ограничиваем <= 48 байт UTF-8!
  while (text.length() > 48) {
    int i = text.length() - 1;
    while (i > 0 && ((uint8_t)text[i] & 0xC0) == 0x80) i--;
    text.remove(i);
  }
  uint8_t payloadLen = 3 + text.length();
  uint8_t recLen = 4 + payloadLen;
  uint8_t buf[64];
  memset(buf, 0, sizeof(buf));
  int p = 0;
  buf[p++] = 0x03;
  buf[p++] = recLen;
  buf[p++] = 0xD1;
  buf[p++] = 0x01;
  buf[p++] = payloadLen;
  buf[p++] = 'T';
  buf[p++] = 0x02;
  buf[p++] = 'r';
  buf[p++] = 'u';
  for (size_t i = 0; i < text.length(); i++) buf[p++] = (uint8_t)text[i];
  buf[p++] = 0xFE;

  int pages = (p + 3) / 4;
  uint8_t cc[4]{};
  if (!s_nfc.ntag2xx_ReadPage(3, cc) || cc[0] != 0xE1 || (cc[1] >> 4) != 1 ||
      (cc[3] & 15) != 0 || pages * 4 > cc[2] * 8) {
    pn532RfOff();
    uiToast("Запись недоступна", "Проверь тип, объём и доступ", COL_RED);
    return;
  }
  // Publish the TLV length only after the remaining pages have been verified.
  uint8_t emptyRecord[4]{0x03, 0, 0xFE, 0};
  uint8_t firstPage[4]{};
  bool ok = s_nfc.ntag2xx_WritePage(4, emptyRecord) && s_nfc.ntag2xx_ReadPage(4, firstPage) &&
            memcmp(emptyRecord, firstPage, 4) == 0;
  for (int i = 1; ok && i < pages; i++) {
    uint8_t check[4];
    if (!s_nfc.ntag2xx_WritePage(4 + i, buf + i * 4) ||
        !s_nfc.ntag2xx_ReadPage(4 + i, check) || memcmp(check, buf + i * 4, sizeof(check)) != 0) {
      ok = false;
      break;
    }
  }
  if (ok) ok = s_nfc.ntag2xx_WritePage(4, buf) && s_nfc.ntag2xx_ReadPage(4, firstPage) &&
               memcmp(firstPage, buf, 4) == 0;
  pn532RfOff();
  uiToast(ok ? "Записано на NTAG!" : "Ошибка записи", ok ? "Проверь чтением NDEF" : "Метка закрыта/убрана",
          ok ? COL_GREEN : COL_RED, 1500);
}

// 4. Сравнение двух карт (UID Diff)
static void nfcCompare() {
  if (!nfcEnsureInit()) { uiToast("PN532 не отвечает", "", COL_RED); return; }
  String uidA = "", uidB = "";
  for (int step = 0; step < 2; step++) {
    uiBegin("NFC · Сравнение карт", COL_RED);
    uiTextCenter(98, step == 0 ? "Приложи КАРТУ #1..." : "Убери #1 и приложи КАРТУ #2...",
                 COL_ACCENT, UI_FONT);
    if (step == 1) uiTextCenter(124, "Карта #1: " + uidA, COL_GREEN);
    uiFooter("◀ Отмена");
    uiFlush();
    bool awaitingRemoval = step == 1;
    Pn532Tag tag;
    while (true) {
      if (readPn532Tag(s_nfc, Wire, tag, 180)) {
        if (awaitingRemoval) {
          if (inputPoll() == KEY_LEFT) { pn532RfOff(); return; }
          delay(40);
          continue;
        }
        String u = formatUid(tag.uid, tag.length);
        if (step == 0) { uidA = u; break; }
        else { uidB = u; break; }
      } else awaitingRemoval = false;
      KeyId k = inputPoll();
      if (k == KEY_LEFT) { pn532RfOff(); return; }
      delay(20);
    }
  }
  pn532RfOff();

  bool same = (uidA == uidB);
  while (true) {
    uiBegin("NFC · Результат Diff", COL_RED);
    canvas->fillRoundRect(8, 38, SCREEN_W - 16, 166, 8, COL_CARD);
    canvas->drawRoundRect(8, 38, SCREEN_W - 16, 166, 8, same ? COL_GREEN : COL_YELLOW);
    uiTextCenter(68, same ? "UID СОВПАДАЮТ!" : "КАРТЫ РАЗНЫЕ", same ? COL_GREEN : COL_YELLOW, UI_FONT);
    uiText(18, 108, "Карта #1: " + uidA, COL_TEXT);
    uiText(18, 134, "Карта #2: " + uidB, COL_TEXT);
    uiFooter("◀ Выход");
    uiFlush();
    KeyId k = inputPoll();
    if (k == KEY_LEFT || k == KEY_OK) break;
    delay(15);
  }
}

// 5. Сохранённые метки (SD) + удаление
static void nfcSavedList() {
  auto files = sdListFiles(DIR_NFC);
  if (files.empty()) { uiToast("Список пуст", "Нет файлов в /desperado/nfc", COL_YELLOW, 1300); return; }
  int sel = 0;
  while (!files.empty()) {
    const KeyId k = uiChooseMenu("NFC · Сохранённые", COL_RED, files.size(), sel,
                                 [&](int i) { return MenuItem(files[i], MenuIcon::File); },
                                 {"Читать", "Удалить"});
    if (k == KEY_LEFT) break;
    else if (k == KEY_RIGHT) {
      if (uiConfirm("Удалить файл?", files[sel].c_str())) {
        sdDeleteFile(String(DIR_NFC) + "/" + files[sel]);
        files = sdListFiles(DIR_NFC);
      }
    } else if (k == KEY_OK) {
      String txt = sdReadFile(String(DIR_NFC) + "/" + files[sel], 2000);
      std::vector<String> lines;
      int p = 0;
      while (p < (int)txt.length()) {
        int nl = txt.indexOf('\n', p);
        if (nl < 0) nl = txt.length();
        String line = txt.substring(p, nl);
        do {
          String part = utf8Clip(line, 29);
          lines.push_back(part);
          line.remove(0, part.length());
        } while (line.length());
        p = nl + 1;
      }
      int sc = 0;
      inputWaitRelease();
      while (true) {
        uiBegin(files[sel], COL_RED);
        for (int i = 0; i < 10 && (sc + i) < (int)lines.size(); i++) {
          uiText(8, 44 + i * 17, lines[sc + i], COL_TEXT);
        }
        uiFooter("▲▼ Прокрутка · ◀ Назад");
        uiFlush();
        KeyId k2 = inputPoll();
        if (k2 == KEY_UP && sc > 0) sc--;
        else if (k2 == KEY_DOWN && sc + 10 < (int)lines.size()) sc++;
        else if (k2 == KEY_LEFT) break;
        delay(15);
      }
      inputWaitRelease();
    }
  }
}

void appNfcRun() {
  if (!nfcEnsureInit()) {
    uiToast("PN532 не найден", "Проверь DIP 1=ON 2=OFF", COL_RED, 1600);
    return;
  }
  pn532RfOff(); // В меню поле держим выключенным (~100 мА экономии!)

  const MenuItem items[] = {
    {"Чтение карты", MenuIcon::Read, "UID и NDEF"},
    {"Страницы метки", MenuIcon::File, "NTAG / Ultralight"},
    {"Запись текста", MenuIcon::Write, "Для перезаписываемых NTAG21x"},
    {"Сравнение двух карт", MenuIcon::Compare, "Проверка совпадения UID"},
    {"Сохранённые метки", MenuIcon::Folder, "Файлы на microSD"}
  };
  int sel = 0;
  const String title = "NFC / RFID · PN532 v" + String((hw.pnVersion >> 16) & 0xFF) + "." +
                       String((hw.pnVersion >> 8) & 0xFF);
  while (true) {
    if (uiChooseMenu(title, COL_RED, items, sel) == KEY_LEFT) break;
    inputWaitRelease();
    if (sel == 0) nfcReadUid();
    else if (sel == 1) nfcDumpMemory();
    else if (sel == 2) nfcWriteNdef();
    else if (sel == 3) nfcCompare();
    else if (sel == 4) nfcSavedList();
    pn532RfOff();
    inputWaitRelease();
  }
  pn532RfOff();
}
