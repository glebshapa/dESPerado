#include "apps.h"
#include "hw_core.h"
#include "ui_menu.h"
#include <esp_system.h>

static const char* resetName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "POWERON";
    case ESP_RST_SW:       return "SW_RESET";
    case ESP_RST_BROWNOUT: return "BROWNOUT!";
    case ESP_RST_PANIC:    return "PANIC";
    case ESP_RST_WDT:      return "WDT";
    default:               return "OTHER";
  }
}

static const char* keyNameRu(KeyId k) {
  switch (k) {
    case KEY_LEFT:  return "ЛЕВО";
    case KEY_UP:    return "ВЕРХ";
    case KEY_DOWN:  return "НИЗ";
    case KEY_RIGHT: return "ПРАВО";
    case KEY_OK:    return "ВВОД";
    default:        return "—";
  }
}

void appDiagRun() {
  unsigned long lastDraw = 0;
  unsigned long leftHoldStart = 0;
  esp_reset_reason_t rr = esp_reset_reason();

  while (true) {
    int mv = inputReadMv();
    KeyId kLive = decodeKeyMv(mv);

    // Короткое нажатие любой из 5 кнопок показывает её напряжение,
    // а удержание ◀ (1.0 сек) заполняет экранную кнопку [ Выход ] и выходит!
    int holdPct = 0;
    if (kLive == KEY_LEFT) {
      if (leftHoldStart == 0) leftHoldStart = millis();
      unsigned long held = millis() - leftHoldStart;
      holdPct = constrain((int)(held * 100 / 1000), 0, 100);
      if (held >= 1000) { inputWaitRelease(); break; }
    } else {
      leftHoldStart = 0;
    }

    if (millis() - lastDraw > 110 || holdPct > 0) {
      lastDraw = millis();
      int irIdle = digitalRead(PIN_IR_RX);

      uiBegin("Диагностика железа", COL_ACCENT);
      auto line = [](int x, int y, const String& k, const String& v, uint16_t vc) {
        uiText(x, y, k, COL_MUTED);
        uiText(x + 70, y, v, vc);
      };

      line(8,   44, "Flash:",   String(ESP.getFlashChipSize()/1048576) + " МБ", COL_GREEN);
      line(144, 44, "PSRAM:",   String(ESP.getFreePsram()/1024) + " КБ", COL_GREEN);
      line(8,   61, "SRAM:",    String(ESP.getFreeHeap()/1024) + " КБ св.", COL_ACCENT);
      line(144, 61, "Сброс:",   resetName(rr), rr == ESP_RST_BROWNOUT ? COL_RED : COL_GREEN);
      line(8,   78, "microSD:", hw.sdReady ? "OK (SPI2)" : "Нет", hw.sdReady ? COL_GREEN : COL_YELLOW);
      line(144, 78, "SX1276:",  hw.sx1276Ready ? ("0x" + String(hw.sxVersion, HEX)) : "ERR", hw.sx1276Ready ? COL_GREEN : COL_RED);
      line(8,   95, "PN532:",   hw.pn532Ready ? "I2C 0x24" : "Нет", hw.pn532Ready ? COL_GREEN : COL_RED);
      line(144, 95, "ИК RX:",   irIdle ? "HIGH" : "LOW!", irIdle ? COL_GREEN : COL_RED);
      line(8,  112, "Аптайм:",  String(millis()/1000) + " с", COL_TEXT);
      line(144,112, "Режим:",   SAFE_NO_ELECTROLYTICS ? "SAFE" : "FULL", SAFE_NO_ELECTROLYTICS ? COL_YELLOW : COL_GREEN);

      canvas->fillRoundRect(8, 124, SCREEN_W - 16, 56, 6, COL_CARD);
      canvas->drawRoundRect(8, 124, SCREEN_W - 16, 56, 6, COL_ACCENT);
      uiText(16, 142, "Тест 5 кнопок AD Keyboard (GPIO1):", COL_ACCENT);
      uiText(16, 166, String(mv) + " мВ   →   " + keyNameRu(kLive), COL_TEXT, u8g2_font_10x20_t_cyrillic);

      // Экранная кнопка [ Выход ] с живой полосой заполнения при удержании ◀
      int bx = 8, by = 186, bw = SCREEN_W - 16, bh = 26;
      canvas->fillRoundRect(bx, by, bw, bh, 5, COL_CARD);
      if (holdPct > 0) {
        int fw = (bw - 2) * holdPct / 100;
        if (fw > 2) canvas->fillRoundRect(bx + 1, by + 1, fw, bh - 2, 4, 0x7000);
      }
      canvas->drawRoundRect(bx, by, bw, bh, 5, holdPct > 0 ? COL_RED : COL_BORDER);
      uiTextCenter(by + 17, holdPct > 0 ? "Выход..." : "[ Выход: удерживай ◀ 1 сек ]",
                   holdPct > 0 ? COL_TEXT : COL_RED, u8g2_font_6x13B_t_cyrillic);

      uiFooter("Короткое нажатие — тест · Держи ◀ — выход");
      uiFlush();
    }
    delay(20);
  }
}

static void appCalibrateScreen() {
  const char* names[] = {"Верхний левый", "Верхний правый", "Нижний правый", "Нижний левый"};
  const MenuItem finish[] = {
    {"Сохранить", MenuIcon::Check, "Применить контур экрана"},
    {"Пройти углы ещё раз", MenuIcon::Calibrate, "Продолжить настройку"},
    {"Отменить", MenuIcon::Back, "Вернуть прежний контур"}
  };
  ScreenCorners draft = uiScreenCorners();

  while (true) {
    for (int corner = 0; corner < 4; ++corner) {
      bool redraw = true;
      while (true) {
        if (redraw) {
          redraw = false;
          uiBegin("Калибровка экрана", COL_ACCENT);
          const ScreenPoint& point = draft.points[corner];
          uiTextCenter(74, String(corner + 1) + "/4 · " + names[corner], COL_YELLOW);
          uiTextCenter(105, "X " + String(point.x) + "   Y " + String(point.y), COL_TEXT,
                       u8g2_font_10x20_t_cyrillic);
          uiTextCenter(143, "Сдвигай метку к углу рамки", COL_TEXT);
          uiTextCenter(165, "Удерживай OK 10 с для сброса", COL_MUTED);
          uiFooter("Стрелки · OK Дальше");
          canvas->drawRect(0, 0, SCREEN_W, SCREEN_H, COL_ACCENT);
          const bool right = corner == 1 || corner == 2;
          const bool bottom = corner >= 2;
          canvas->fillRect(right ? SCREEN_W - 25 : 0, bottom ? SCREEN_H - 3 : 0, 25, 3, COL_YELLOW);
          canvas->fillRect(right ? SCREEN_W - 3 : 0, bottom ? SCREEN_H - 25 : 0, 3, 25, COL_YELLOW);
          uiFlush(&draft);
        }

        const KeyId key = inputPoll(true);
        if (key == KEY_SCREEN_RESET) return;
        if (key == KEY_OK) break;
        const int dx = (key == KEY_RIGHT) - (key == KEY_LEFT);
        const int dy = (key == KEY_DOWN) - (key == KEY_UP);
        if (dx || dy) redraw = draft.move(corner, dx, dy);
        delay(12);
      }
    }

    int action = 0;
    while (true) {
      const KeyId key = uiChooseMenu("Проверь контур экрана", COL_ACCENT, finish, action,
                                       {"Подтвердить", nullptr, "Отменить"}, &draft);
      if (key == KEY_LEFT || key == KEY_SCREEN_RESET || action == 2) return;
      if (action == 1) break;
      if (uiSaveScreenCorners(draft)) return;
      uiToast("Ошибка сохранения", "Повтори выбор «Сохранить»", COL_RED);
    }
  }
}

void appSettingsRun() {
  int sel = 0;
  while (true) {
    const String savedWf = prefs.getString("wf_ssid", "");
    const MenuItem items[] = {
      {"Яркость экрана", MenuIcon::Brightness, String(hw.brightness) + "%"},
      {"Поворот экрана", MenuIcon::Rotate, hw.rotation == 1 ? "Альбом 90°" : "Альбом 270°"},
      {"Калибровка экрана", MenuIcon::Calibrate, "Держи OK 10 с для сброса"},
      {"Перемонтировать microSD", MenuIcon::Sd, "Повторно подключить карту"},
      {"Забыть Wi-Fi", MenuIcon::Wifi, savedWf.length() ? savedWf : String("Список пуст")}
    };
    if (uiChooseMenu("Настройки", COL_ACCENT, items, sel, {"Изменить"}) == KEY_LEFT) break;
    inputWaitRelease();
    if (sel == 0) {
      uint8_t nb = hw.brightness + 20;
      if (nb > 100) nb = 20;
      uiSetBrightness(nb);
    } else if (sel == 1) {
      uiSetRotation(hw.rotation == 1 ? 3 : 1);
    } else if (sel == 2) {
      appCalibrateScreen();
    } else if (sel == 3) {
      bool ok = sdMount();
      uiToast(ok ? "microSD готова!" : "SD не найдена", ok ? "Папки проверены" : "Проверь карту FAT32",
              ok ? COL_GREEN : COL_RED, 1000);
    } else if (sel == 4) {
      prefs.remove("wf_ssid");
      prefs.remove("wf_pass");
      radioAllOff();
      uiToast("Wi-Fi забыт", "Сохранённый пароль удалён", COL_YELLOW, 1000);
    }
    inputWaitRelease();
  }
}
