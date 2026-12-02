#include "apps.h"
#include "hw_core.h"
#include "tv_match.h"
#include "ui_menu.h"
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>

static IRrecv s_irRecv(PIN_IR_RX, 1024, 20, true);
static IRsend s_irSend(PIN_IR_TX);
static bool s_irInited = false;
constexpr size_t MAX_RAW_TIMINGS = 1024;

// Copy exactly the transmitted marks/spaces. rawbuf[0] is the idle gap.
static bool copyTimings(const decode_results& res, size_t limit, std::vector<uint16_t>& out) {
  out.clear();
  if (res.overflow || res.rawlen < 2) return false;
  for (uint16_t i = 1; i < res.rawlen; ++i) {
    uint32_t us = uint32_t(res.rawbuf[i]) * kRawTick;
    while (us > UINT16_MAX) {
      if (out.size() + 2 >= limit) { out.clear(); return false; }
      out.push_back(UINT16_MAX);
      out.push_back(0);
      us -= UINT16_MAX;
    }
    if (out.size() >= limit) { out.clear(); return false; }
    out.push_back(us);
  }
  return true;
}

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
    case NEC:       s_irSend.sendNEC(val, bits, 1); break;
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
          hasCode = copyTimings(res, MAX_RAW_TIMINGS, rawTimings);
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
        uiTextCenter(104, "Нажми кнопку на пульте", COL_TEXT, UI_FONT);
        uiTextCenter(128, "NEC / Samsung / Sony / RAW", COL_MUTED);
      } else {
        uiText(16, 58, isRaw ? "Пойман RAW-сигнал!" : "Сигнал декодирован!", COL_GREEN, UI_FONT);
        uiText(16, 84, "Протокол: " + lastProtoStr, COL_ACCENT);
        if (!isRaw) uiText(16, 106, "Битность: " + String(lastBits) + " бит", COL_TEXT);
        uiText(16, 130, "Данные:", COL_MUTED);
        uiText(16, 152, lastHex, COL_YELLOW, UI_FONT);
        uiText(16, 184, "► Повтор · OK Сохранить", COL_MUTED);
      }
      uiFooter(hasCode ? "OK Запись  ► Повтор  ◀ Назад" : "Ожидание ИК · ◀ Назад");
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
      uiFooter("OK Послать · ◀ с края выход");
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

static const char* const tvKeyNames[TV_KEY_COUNT] = {
  "Питание", "Вход", "Без звука", "Канал +", "Вверх", "Громкость +", "Влево", "OK",
  "Вправо", "Канал −", "Вниз", "Громкость −", "Назад", "Домой", "Меню"
};

static void irFindProfile() {
  std::vector<TvCandidate> remaining;
  for (int b = 0; b < TV_IR_BRAND_COUNT; ++b)
    for (int p = 0; p < TV_IR_BRANDS[b].count; ++p)
      remaining.push_back({&TV_IR_BRANDS[b], &TV_IR_BRANDS[b].profiles[p]});

  const TvKey order[] = {TvKey::Power, TvKey::VolumeUp, TvKey::Mute, TvKey::Menu, TvKey::Home,
    TvKey::Down, TvKey::Up, TvKey::Right, TvKey::Left, TvKey::Ok, TvKey::Input, TvKey::Back,
    TvKey::ChannelUp, TvKey::ChannelDown, TvKey::VolumeDown};
  for (TvKey k : order) {
    const auto probes = tvProbes(remaining, k);
    const bool required = k == TvKey::Power || k == TvKey::VolumeUp;
    if (!required && (remaining.size() < 2 || probes.empty())) continue;
    if (!required && probes.size() == 1 && std::all_of(remaining.begin(), remaining.end(),
        [&](const TvCandidate& c) { return c.key(k).available(); })) continue;

    bool matched = false;
    for (const auto& probe : probes) {
      bool sent = false;
      while (true) {
        uiBegin("Подбор ИК · " + String(remaining.size()) + " проф.", COL_YELLOW);
        uiTextCenter(62, tvKeyNames[static_cast<int>(k)], COL_YELLOW, u8g2_font_10x20_t_cyrillic);
        uiTextCenter(92, probe.brand->name);
        uiTextCenter(115, probe.profile->name, COL_ACCENT);
        uiTextCenter(151, sent ? "ТВ выполнил команду?" : "Направь передатчик на ТВ");
        uiTextCenter(178, "◀ Завершить подбор", COL_MUTED);
        uiFooter(sent ? "OK Да  ▼ Нет  ► Повтор" : "OK Послать");
        uiFlush();
        KeyId key;
        do { key = inputPoll(); delay(10); } while (key == KEY_NONE);
        inputWaitRelease();
        if (key == KEY_LEFT) return;
        if ((!sent && key == KEY_OK) || key == KEY_RIGHT) {
          irSendTv(probe.key(k));
          sent = true;
        } else if (sent && (key == KEY_OK || key == KEY_DOWN)) {
          filterTvMatches(remaining, k, probe.key(k), key == KEY_OK);
          if (key == KEY_OK && k == TvKey::Power) {
            uiBegin("Проверка громкости", COL_YELLOW);
            uiTextCenter(92, "Для проверки включи ТВ");
            uiTextCenter(120, "► Повторить питание");
            uiFooter("OK Готово · ◀ Отмена");
            uiFlush();
            for (;;) {
              KeyId power = inputPoll();
              if (power == KEY_LEFT) return;
              if (power == KEY_OK) break;
              if (power == KEY_RIGHT) { irSendTv(probe.key(k)); inputWaitRelease(); }
              delay(12);
            }
          }
          matched = key == KEY_OK;
          break;
        }
      }
      if (matched) break;
    }
    if (remaining.empty()) {
      uiToast("Совпадений нет", "Попробуй обучение пульта", COL_YELLOW, 1800);
      return;
    }
  }

  int sel = 0;
  inputWaitRelease();
  KeyId result = uiChooseMenu(remaining.size() == 1 ? "Подобран профиль" : "Совместимые профили",
      COL_GREEN, remaining.size(), sel, [&](int i) {
        return MenuItem(remaining[i].profile->name, MenuIcon::Remote, remaining[i].brand->name);
      });
  if (result != KEY_LEFT) {
    const auto match = remaining[sel];
    prefs.putString("ir_match", String(match.brand->name) + "/" + match.profile->name);
    inputWaitRelease();
    irTvRemote(*match.brand, *match.profile);
  }
}

// One independently replaceable NVS blob per learned key. A failed write keeps the old key.
struct LearnedKey {
  uint64_t value;
  uint16_t count;
  uint8_t bits;
  TvIrProtocol protocol;
  uint16_t timings[256];
};

static String learnedKeyName(int key) { return "tvkey" + String(key); }

static void irPersonalRemote() {
  const MenuItem modes[] = {{"Открыть пульт", MenuIcon::Remote}, {"Обучить кнопку", MenuIcon::Receive}};
  int mode = 0, selected = 0;
  const TvIrBrand brand{"Мой ТВ", nullptr, 0};
  while (uiChooseMenu("Мой ИК-пульт", COL_YELLOW, modes, mode) != KEY_LEFT) {
    inputWaitRelease();
    if (mode == 0) {
      TvIrProfile profile{"ИК", {}};
      std::vector<std::vector<uint16_t>> timings(TV_KEY_COUNT);
      for (int i = 0; i < TV_KEY_COUNT; ++i) {
        LearnedKey key{};
        String name = learnedKeyName(i);
        size_t bytes = prefs.getBytesLength(name.c_str());
        if (bytes < offsetof(LearnedKey, timings) || bytes > sizeof(key) ||
            prefs.getBytes(name.c_str(), &key, bytes) != bytes) continue;
        if (key.protocol == TvIrProtocol::Raw && key.count && key.count <= 256 &&
            bytes == offsetof(LearnedKey, timings) + key.count * sizeof(uint16_t)) {
          timings[i].assign(key.timings, key.timings + key.count);
          profile.buttons[i] = TvIrSignal(38, key.count, timings[i].data());
        } else if (key.protocol > TvIrProtocol::None && key.protocol < TvIrProtocol::Raw && key.bits && key.bits <= 64)
          profile.buttons[i] = TvIrSignal(key.protocol, key.bits, key.value);
      }
      irTvRemote(brand, profile);
    } else {
      if (uiChooseMenu("Какую кнопку обучить?", COL_YELLOW, TV_KEY_COUNT, selected, [](int i) {
          return MenuItem(tvKeyNames[i], MenuIcon::Receive);
      }) == KEY_LEFT) continue;
      inputWaitRelease();
      uiBegin("Обучение · " + String(tvKeyNames[selected]), COL_YELLOW);
      uiTextCenter(96, "Нажми эту кнопку");
      uiTextCenter(121, "на штатном ИК-пульте");
      uiFooter("◀ Отмена");
      uiFlush();
      irStart();
      for (;;) {
        if (inputPoll() == KEY_LEFT) break;
        decode_results res{};
        if (!s_irRecv.decode(&res)) { delay(12); continue; }
        if (res.repeat || res.overflow || res.rawlen < 10) { s_irRecv.resume(); continue; }
        LearnedKey key{};
        switch (res.decode_type) {
          case NEC: key.protocol = TvIrProtocol::Nec; break;
          case SAMSUNG: key.protocol = TvIrProtocol::Samsung; break;
          case RC5: case RC5X: key.protocol = TvIrProtocol::Rc5; break;
          case RC6: key.protocol = TvIrProtocol::Rc6; break;
          case SONY: key.protocol = TvIrProtocol::Sony; break;
          case PANASONIC: key.protocol = TvIrProtocol::Panasonic; break;
          default: break;
        }
        key.bits = res.bits;
        key.value = res.value;
        if (key.protocol == TvIrProtocol::None || !res.bits || res.bits > 64) {
          key.protocol = TvIrProtocol::Raw;
          std::vector<uint16_t> raw;
          if (!copyTimings(res, 256, raw)) {
            uiToast("Слишком длинный сигнал", "Используй Приём и запись", COL_RED);
            break;
          }
          key.count = raw.size();
          memcpy(key.timings, raw.data(), key.count * sizeof(uint16_t));
        }
        size_t size = offsetof(LearnedKey, timings) + key.count * sizeof(uint16_t);
        bool saved = prefs.putBytes(learnedKeyName(selected).c_str(), &key, size) == size;
        uiToast(saved ? "Кнопка сохранена" : "Ошибка записи NVS", tvKeyNames[selected], saved ? COL_GREEN : COL_RED);
        break;
      }
      irStop();
    }
    inputWaitRelease();
  }
}

static void irTvProfiles() {
  int selectedBrand = 0;
  const String last = prefs.getString("ir_match", "");
  for (int i = 0; i < TV_IR_BRAND_COUNT; ++i)
    if (last.startsWith(String(TV_IR_BRANDS[i].name) + "/")) selectedBrand = i;
  while (true) {
    const KeyId brandKey = uiChooseMenu("Пульты телевизоров", COL_YELLOW, TV_IR_BRAND_COUNT, selectedBrand,
      [](int i) {
        return MenuItem(TV_IR_BRANDS[i].name, MenuIcon::Remote, "Профилей: " + String(TV_IR_BRANDS[i].count));
      });
    if (brandKey == KEY_LEFT) return;
    inputWaitRelease();

    const TvIrBrand& brand = TV_IR_BRANDS[selectedBrand];
    int selectedProfile = 0;
    for (int i = 0; i < brand.count; ++i)
      if (last == String(brand.name) + "/" + brand.profiles[i].name) selectedProfile = i;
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
                                 {"Послать", "Удалить"});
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
    uiText(16, 62, "Тест ИК-передатчика (38 кГц)", COL_YELLOW, UI_FONT);
    uiText(16, 88, "NEC 00FF00FF · TX " + String(sent), COL_TEXT);
    uiText(16, 116, "Статус: " + loopMsg, COL_ACCENT);
    uiText(16, 148, "Направь TX на приёмник RX", COL_MUTED);
    uiFooter("OK Послать импульс · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_OK) {
      s_irRecv.resume();
      s_irSend.sendNEC(0x00FF00FF, 32);
      delay(45);
      decode_results result{};
      bool echoed = s_irRecv.decode(&result) && result.decode_type == NEC && result.value == 0x00FF00FF;
      s_irRecv.resume();
      ++sent;
      loopMsg = echoed ? "Код принят на GPIO39" : "Нет эха на GPIO39";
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
    {"Подбор профиля", MenuIcon::Target, "Питание, громкость и меню"},
    {"Мой ИК-пульт", MenuIcon::Remote, "Обучение со штатного пульта"},
    {"Тест ИК-передатчика", MenuIcon::Diagnostics, "GPIO40 · 38 кГц"}
  };
  int sel = 0;
  while (true) {
    if (uiChooseMenu("ИК-пульт · 38 кГц", COL_YELLOW, items, sel) == KEY_LEFT) break;
    inputWaitRelease();
    if (sel == 0) irCapture();
    else if (sel == 1) irTvProfiles();
    else if (sel == 2) irSavedRemotes();
    else if (sel == 3) irFindProfile();
    else if (sel == 4) irPersonalRemote();
    else if (sel == 5) irTxTest();
    irStop();
    inputWaitRelease();
  }
  irStop();
}
