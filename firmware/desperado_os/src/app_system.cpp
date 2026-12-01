#include "apps.h"
#include "hw_core.h"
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

void appSettingsRun() {
  int sel = 0;
  const int CNT = 4;
  while (true) {
    uiBegin("Настройки", COL_ACCENT);

    String s0 = "Яркость экрана: " + String(hw.brightness) + "%";
    String s1 = String("Поворот: ") + (hw.rotation == 1 ? "Альбом 90° (верх→лево)" : "Альбом 270° (180°)");
    String s2 = "Перемонтировать microSD";
    String savedWf = prefs.getString("wf_ssid", "");
    String s3 = "Забыть Wi-Fi (" + (savedWf.length() ? utf8Clip(savedWf, 12) : String("пусто")) + ")";
    const char* items[] = { s0.c_str(), s1.c_str(), s2.c_str(), s3.c_str() };
    uiDrawMenuList(items, CNT, sel, 34, 28);

    canvas->fillRoundRect(8, 152, SCREEN_W - 16, 58, 6, COL_CARD);
    canvas->drawRoundRect(8, 152, SCREEN_W - 16, 58, 6, SAFE_NO_ELECTROLYTICS ? COL_YELLOW : COL_GREEN);
    if (SAFE_NO_ELECTROLYTICS) {
      uiText(16, 172, "SAFE_NO_ELECTROLYTICS = 1 (без E1-E4)", COL_YELLOW, u8g2_font_6x13B_t_cyrillic);
      uiText(16, 192, "После пайки E1-E4 поставь 0 в platformio.ini", COL_MUTED);
    } else {
      uiText(16, 172, "Полный режим (E1-E4 впаяны)", COL_GREEN, u8g2_font_6x13B_t_cyrillic);
      uiText(16, 192, "LoRa TX доступен до +20 dBm", COL_MUTED);
    }

    uiFooter("▲▼ Пункт · OK/► Изменить · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel - 1 + CNT) % CNT;
    else if (k == KEY_DOWN) sel = (sel + 1) % CNT;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK || k == KEY_RIGHT) {
      if (sel == 0) {
        uint8_t nb = hw.brightness + 20;
        if (nb > 100) nb = 20;
        uiSetBrightness(nb);
      } else if (sel == 1) {
        uiSetRotation(hw.rotation == 1 ? 3 : 1);
      } else if (sel == 2) {
        bool ok = sdMount();
        uiToast(ok ? "microSD готова!" : "SD не найдена", ok ? "Папки проверены" : "Проверь карту FAT32",
                ok ? COL_GREEN : COL_RED, 1000);
      } else if (sel == 3) {
        prefs.remove("wf_ssid");
        prefs.remove("wf_pass");
        radioAllOff();
        uiToast("Wi-Fi забыт", "Сохранённый пароль удалён", COL_YELLOW, 1000);
      }
    }
    delay(15);
  }
}
