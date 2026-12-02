#include "apps.h"
#include "hw_core.h"
#include "tv_ir_profiles.h"
#include "ui_menu.h"
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>

static IRrecv s_irRecv(PIN_IR_RX, 1024, 20, true);
static IRsend s_irSend(PIN_IR_TX);
static bool s_irInited = false;
constexpr size_t MAX_RAW_TIMINGS = 1024;

static void irStart() {
  if (!s_irInited) {
    s_irRecv.enableIRIn();
    s_irSend.begin();
    s_irInited = true;
  } else {
    s_irRecv.resume();
  }
}

static void irStop() {
  if (s_irInited) s_irRecv.pause();
}

static bool supportedProtocol(decode_type_t proto) {
  return proto == NEC || proto == SAMSUNG || proto == SONY || proto == LG ||
         proto == RC5 || proto == RC6 || proto == PANASONIC || proto == JVC;
}

static bool irSendProto(decode_type_t proto, uint64_t val, uint16_t bits) {
  if (!supportedProtocol(proto) || bits == 0 || bits > 64) return false;
  irStart();
  s_irRecv.pause();
  switch (proto) {
    case NEC:       s_irSend.sendNEC(val, bits); break;
    case SAMSUNG:   s_irSend.sendSAMSUNG(val, bits); break;
    case SONY:      s_irSend.sendSony(val, bits, 2); break;
    case LG:        s_irSend.sendLG(val, bits); break;
    case RC5:       s_irSend.sendRC5(val, bits); break;
    case RC6:       s_irSend.sendRC6(val, bits); break;
    case PANASONIC: s_irSend.sendPanasonic64(val, bits); break;
    case JVC:       s_irSend.sendJVC(val, bits); break;
    default:        break;
  }
  delay(40);
  s_irRecv.resume();
  return true;
}

// 1. Приём и запись сигнала (Протоколы + RAW для кондиционеров и редких пультов!)
static void irCapture() {
  irStart();
  decode_results res;
  bool hasCode = false, isRaw = false;
  decode_type_t lastProto = UNKNOWN;
  uint64_t lastVal = 0;
  uint16_t lastBits = 0;
  String lastProtoStr = "-", lastHex = "-";
  std::vector<uint16_t> rawTimings;

  bool dirty = true;
  while (true) {
    if (s_irRecv.decode(&res)) {
      if (!res.repeat && res.rawlen > 10) {
        hasCode = !res.overflow;
        if (hasCode && supportedProtocol(res.decode_type) && res.bits > 0 && res.bits <= 64) {
          isRaw = false;
          lastProto = res.decode_type;
          lastVal = res.value;
          lastBits = res.bits;
          lastProtoStr = String(typeToString(res.decode_type));
          lastHex = "0x" + uint64ToString(res.value, 16);
          rawTimings.clear();
        } else {
          // Сохраняем сырые микросекунды (RAW)!
          isRaw = true;
          lastProto = UNKNOWN;
          lastProtoStr = "RAW (" + String(res.rawlen - 1) + " имп)";
          rawTimings.clear();
          const uint16_t len = getCorrectedRawLength(&res);
          uint16_t* arr = hasCode && len <= MAX_RAW_TIMINGS ? resultToRawArray(&res) : nullptr;
          hasCode = arr && len > 0;
          if (arr) {
            rawTimings.assign(arr, arr + len);
            delete[] arr;
          }
          lastHex = "38 кГц · " + String(rawTimings.size()) + " отсч.";
        }
        dirty = true;
      }
      s_irRecv.resume();
    }

    if (dirty) {
      dirty = false;
      uiBegin("ИК · Приём с пульта", COL_YELLOW);
      canvas->fillRoundRect(8, 34, SCREEN_W - 16, 174, 8, COL_CARD);
      canvas->drawRoundRect(8, 34, SCREEN_W - 16, 174, 8, hasCode ? COL_GREEN : COL_BORDER);
      if (!hasCode) {
        uiTextCenter(104, "Нажми кнопку на пульте", COL_TEXT, u8g2_font_6x13B_t_cyrillic);
        uiTextCenter(128, "Поддержка NEC/Samsung/Sony + RAW", COL_MUTED);
      } else {
        uiText(16, 58, isRaw ? "Пойман RAW-сигнал!" : "Сигнал декодирован!", COL_GREEN, u8g2_font_6x13B_t_cyrillic);
        uiText(16, 84, "Протокол: " + lastProtoStr, COL_ACCENT);
        if (!isRaw) uiText(16, 106, "Битность: " + String(lastBits) + " бит", COL_TEXT);
        uiText(16, 130, "Данные:", COL_MUTED);
        uiText(16, 152, lastHex, COL_YELLOW, u8g2_font_6x13B_t_cyrillic);
        uiText(16, 184, "► Мгновенный повтор · OK Сохранить", COL_MUTED);
      }
      uiFooter(hasCode ? "OK Сохранить · ► Повтор · ◀ Назад" : "Ожидание ИК · ◀ Назад");
      uiFlush();
    }

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (hasCode && k == KEY_RIGHT) {
      uiToast("Отправка ИК...", lastProtoStr.c_str(), COL_YELLOW, 300);
      if (isRaw && !rawTimings.empty()) {
        s_irRecv.pause();
        s_irSend.sendRaw(rawTimings.data(), rawTimings.size(), 38);
        delay(40);
        s_irRecv.resume();
      } else {
        irSendProto(lastProto, lastVal, lastBits);
      }
      dirty = true;
    } else if (hasCode && k == KEY_OK) {
      String name = "tv_btn";
      if (uiKeyboard("Имя ИК-кнопки", name, 18, false)) {
        String clean = sanitizeFileName(name);
        String fn = sdNextFileName(DIR_IR, clean.isEmpty() ? "btn" : clean.c_str(), "ir", !clean.isEmpty());
        String body;
        if (isRaw) {
          body = "TYPE=RAW\nNAME=" + name + "\nFREQ=38\nRAW=";
          for (size_t i = 0; i < rawTimings.size(); i++) {
            if (i) body += ",";
            body += String(rawTimings[i]);
          }
          body += "\n";
        } else {
          body = "TYPE=PROTO\nPROTO=" + String((int)lastProto) + "\nNAME=" + lastProtoStr +
                 "\nBITS=" + String(lastBits) + "\nVAL=" + uint64ToString(lastVal, 16) + "\n";
        }
        if (sdWriteFile(fn, body)) uiToast("Сохранено!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1000);
        else uiToast("Ошибка SD", "Нет карты", COL_RED, 1000);
      }
      dirty = true;
    }
    delay(15);
  }
  irStop();
}

static void irSendTv(const TvIrSignal& signal) {
  static bool toggle = false;
  switch (signal.protocol) {
    case TvIrProtocol::Nec: irSendProto(NEC, signal.value, signal.bits); break;
    case TvIrProtocol::Samsung: irSendProto(SAMSUNG, signal.value, signal.bits); break;
    case TvIrProtocol::Sony: irSendProto(SONY, signal.value, signal.bits); break;
    case TvIrProtocol::Panasonic: irSendProto(PANASONIC, signal.value, signal.bits); break;
    case TvIrProtocol::Rc5:
      toggle = !toggle;
      irSendProto(RC5, toggle ? s_irSend.toggleRC5(signal.value) : signal.value, signal.bits);
      break;
    case TvIrProtocol::Rc6:
      toggle = !toggle;
      irSendProto(RC6, toggle ? s_irSend.toggleRC6(signal.value, signal.bits) : signal.value, signal.bits);
      break;
    case TvIrProtocol::Raw:
    case TvIrProtocol::Rca:
      irStart();
      s_irRecv.pause();
      if (signal.protocol == TvIrProtocol::Raw) {
        s_irSend.sendRaw(signal.timings, signal.timingCount, signal.carrierKhz);
      } else {
        // RCA из IRDB. Заголовок 4/4 мс, посылки 0,5 мс, биты LSB-first.
        s_irSend.sendGeneric(4000, 4000, 500, 2000, 500, 1000, 500, 8000,
                            signal.value, signal.bits, 38, false, 0, 33);
      }
      delay(40);
      s_irRecv.resume();
      break;
    case TvIrProtocol::None: break;
  }
}

static void drawTvKey(TvKey action, int x, int y, bool available, bool selected, bool sent) {
  static const char* const labels[TV_KEY_COUNT] = {
    "POWER", "INPUT", "MUTE",
    "CH+", "", "VOL+",
    "", "OK", "",
    "CH-", "", "VOL-",
    "Назад ТВ", "Домой", "Меню"
  };
  constexpr int width = 84;
  constexpr int height = 28;
  const uint16_t highlight = sent ? COL_GREEN : COL_YELLOW;
  const uint16_t ink = available ? (selected ? highlight : COL_TEXT) : COL_MUTED;
  canvas->fillRoundRect(x, y, width, height, 6, available ? (selected ? COL_CARD_SEL : COL_CARD) : COL_BG);
  canvas->drawRoundRect(x, y, width, height, 6, selected ? highlight : COL_BORDER);

  const char* label = labels[static_cast<int>(action)];
  if (*label) {
    const uint8_t* font = u8g2_font_9x15_t_cyrillic;
    u8f.setFont(font);
    uiText(x + (width - u8f.getUTF8Width(label)) / 2, y + 20, label, ink, font);
  } else {
    const int cx = x + width / 2, cy = y + height / 2;
    const int dx = (action == TvKey::Right) - (action == TvKey::Left);
    const int dy = (action == TvKey::Down) - (action == TvKey::Up);
    canvas->fillTriangle(cx + dx * 8, cy + dy * 8, cx - dx * 5 + dy * 8, cy - dy * 5 + dx * 8,
                         cx - dx * 5 - dy * 8, cy - dy * 5 - dx * 8, ink);
  }
}

static void irTvRemote(const TvIrBrand& brand, const TvIrProfile& profile) {
  constexpr int columns = 3;
  constexpr int rows = TV_KEY_COUNT / columns;
  const String title = String(brand.name) + " · " + profile.name;
  int row = 0, column = 0;
  bool redraw = true, sent = false;
  while (true) {
    const int selected = row * columns + column;
    const TvIrSignal& signal = profile.buttons[selected];
    if (redraw) {
      redraw = false;
      uiBegin(title, COL_YELLOW);
      for (int i = 0; i < TV_KEY_COUNT; ++i) {
        drawTvKey(static_cast<TvKey>(i), 8 + (i % columns) * 90, 37 + (i / columns) * 32,
                  profile.buttons[i].available(), i == selected, sent && i == selected);
      }
      const char* status = sent ? "ИК-команда отправлена" :
                           signal.available() ? "Направь ИК-диод на ТВ" : "Для этой кнопки нет кода";
      uiTextCenter(211, status, sent ? COL_GREEN : COL_MUTED);
      uiFooter("OK Отправить   Слева с края — выход");
      uiFlush();
    }

    const KeyId key = inputPoll(true);
    if (key == KEY_OK && signal.available()) {
      irSendTv(signal);
      sent = redraw = true;
    } else if (key == KEY_LEFT && column == 0) {
      return;
    } else if (key == KEY_UP || key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT) {
      row = constrain(row + (key == KEY_DOWN) - (key == KEY_UP), 0, rows - 1);
      column = constrain(column + (key == KEY_RIGHT) - (key == KEY_LEFT), 0, columns - 1);
      redraw = true;
      sent = false;
    }
    delay(12);
  }
}

static void irTvProfiles() {
  int selectedBrand = 0;
  while (true) {
    const KeyId brandKey = uiChooseMenu("Пульты телевизоров", COL_YELLOW, TV_IR_BRAND_COUNT, selectedBrand,
      [](int i) {
        return MenuItem(TV_IR_BRANDS[i].name, MenuIcon::Remote, "Профилей: " + String(TV_IR_BRANDS[i].count));
      });
    if (brandKey == KEY_LEFT) return;
    inputWaitRelease();

    const TvIrBrand& brand = TV_IR_BRANDS[selectedBrand];
    int selectedProfile = 0;
    while (true) {
      const KeyId profileKey = uiChooseMenu(brand.name, COL_YELLOW, brand.count, selectedProfile,
        [&](int i) { return MenuItem(brand.profiles[i].name, MenuIcon::Remote); });
      if (profileKey == KEY_LEFT) break;
      inputWaitRelease();
      irTvRemote(brand, brand.profiles[selectedProfile]);
      irStop();
      inputWaitRelease();
    }
    inputWaitRelease();
  }
}

// 3. Сохранённые пульты с microSD (поддержка PROTO + RAW + удаление)
static void irSavedRemotes() {
  auto files = sdListFiles(DIR_IR);
  if (files.empty()) { uiToast("Нет сохранённых ИК", "Сначала запиши пульт", COL_YELLOW, 1300); return; }
  int sel = 0;
  while (!files.empty()) {
    const KeyId k = uiChooseMenu("ИК · Сохранённые", COL_YELLOW, files.size(), sel,
                                 [&](int i) { return MenuItem(files[i], MenuIcon::Remote); },
                                 {"Отправить", "Удалить"});
    if (k == KEY_LEFT) break;
    else if (k == KEY_RIGHT) {
      if (uiConfirm("Удалить ИК-кнопку?", files[sel].c_str())) {
        sdDeleteFile(String(DIR_IR) + "/" + files[sel]);
        files = sdListFiles(DIR_IR);
      }
    } else if (k == KEY_OK) {
      String content = sdReadFile(String(DIR_IR) + "/" + files[sel], 6400);
      bool isRaw = content.startsWith("TYPE=RAW");
      if (isRaw) {
        int rpos = content.indexOf("RAW=");
        std::vector<uint16_t> raw;
        if (rpos >= 0) {
          const char* next = content.c_str() + rpos + 4;
          while (*next >= '0' && *next <= '9' && raw.size() < MAX_RAW_TIMINGS) {
            char* end = nullptr;
            const unsigned long value = strtoul(next, &end, 10);
            if (value > UINT16_MAX) break;
            raw.push_back(static_cast<uint16_t>(value));
            next = end;
            if (*next != ',') break;
            ++next;
          }
          if (*next != '\r' && *next != '\n') raw.clear();
        }
        if (!raw.empty()) {
          uiToast("Отправка RAW!", files[sel].c_str(), COL_GREEN, 350);
          irStart();
          s_irRecv.pause();
          s_irSend.sendRaw(raw.data(), raw.size(), 38);
          irStop();
        } else uiToast("Ошибка файла RAW", "", COL_RED, 1000);
      } else if (content.startsWith("TYPE=PROTO")) {
        int proto = UNKNOWN, bits = 0;
        uint64_t val = 0;
        String pname;
        bool valueValid = false;
        int pos = 0;
        while (pos < (int)content.length()) {
          int nl = content.indexOf('\n', pos);
          if (nl < 0) nl = content.length();
          String line = content.substring(pos, nl); line.trim();
          if (line.startsWith("PROTO=")) proto = line.substring(6).toInt();
          else if (line.startsWith("NAME=")) pname = line.substring(5);
          else if (line.startsWith("BITS=")) bits = line.substring(5).toInt();
          else if (line.startsWith("VAL=")) {
            const char* data = line.c_str() + 4;
            char* end = nullptr;
            val = strtoull(data, &end, 16);
            valueValid = end != data && *end == '\0' && *data != '-';
          }
          pos = nl + 1;
        }
        if (valueValid && bits > 0 && bits <= 64 && irSendProto((decode_type_t)proto, val, bits)) {
          irStop();
          uiToast("ИК отправлен", pname.c_str(), COL_GREEN, 350);
        } else uiToast("Ошибка ИК-файла", "", COL_RED, 1000);
      } else uiToast("Неизвестный формат ИК", "", COL_RED, 1000);
    }
  }
}

// 4. Тест ИК-передатчика + проверка отражением на ИК-приёмник!
static void irTxTest() {
  irStart();
  uint32_t sent = 0;
  String loopMsg = "Нажми OK для импульса";
  while (true) {
    uiBegin("ИК · Тест TX (GPIO40)", COL_YELLOW);
    canvas->fillRoundRect(8, 36, SCREEN_W - 16, 166, 8, COL_CARD);
    canvas->drawRoundRect(8, 36, SCREEN_W - 16, 166, 8, COL_BORDER);
    uiText(16, 62, "Тест ИК-передатчика (38 кГц)", COL_YELLOW, u8g2_font_6x13B_t_cyrillic);
    uiText(16, 88, "Код: NEC 0x00FF00FF · Отправлено: " + String(sent), COL_TEXT);
    uiText(16, 116, "Статус: " + loopMsg, COL_ACCENT);
    uiText(16, 148, "Посмотри на диод через камеру телефона", COL_MUTED);
    uiFooter("OK Послать импульс · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_OK) {
      for (int i = 0; i < 3; i++) {
        irSendProto(NEC, 0x00FF00FFULL, 32);
        delay(60);
      }
      sent++;
      loopMsg = "Импульс #" + String(sent) + " отправлен!";
    }
    delay(15);
  }
  irStop();
}

void appIrRun() {
  const MenuItem items[] = {
    {"Приём и запись", MenuIcon::Receive, "Протокол или RAW"},
    {"Пульты телевизоров", MenuIcon::Remote, "Марка и профиль"},
    {"Сохранённые пульты", MenuIcon::Remote, "Команды на microSD"},
    {"Тест ИК-передатчика", MenuIcon::Diagnostics, "GPIO40 · 38 кГц"}
  };
  int sel = 0;
  while (true) {
    if (uiChooseMenu("ИК-пульт · 38 кГц", COL_YELLOW, items, sel) == KEY_LEFT) break;
    inputWaitRelease();
    if (sel == 0) irCapture();
    else if (sel == 1) irTvProfiles();
    else if (sel == 2) irSavedRemotes();
    else if (sel == 3) irTxTest();
    irStop();
    inputWaitRelease();
  }
  irStop();
}
