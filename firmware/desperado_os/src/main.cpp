#include <Arduino.h>
#include <esp_system.h>
#include "config.h"
#include "hw_core.h"
#include "apps.h"
#include "ui_menu.h"

// Read by the Meshtastic image before returning to this slot.
static const char slotIdentity[] __attribute__((section(".rodata_custom_desc"))) = "dESPerado/OS/1";

static const MenuItem MAIN_MENU[] = {
  {"LoRa", MenuIcon::Radio, "868 МГц · Чат, приём и спектр", COL_ORANGE},
  {"NFC / RFID", MenuIcon::Card, "PN532 · 13,56 МГц", COL_RED},
  {"Сети Wi-Fi и BLE", MenuIcon::Wifi, "Аудит, маяки и WebSD", COL_ACCENT},
  {"ИК-пульт", MenuIcon::Infrared, "Приём и передача", COL_YELLOW},
  {"Файлы и инструменты", MenuIcon::Folder, "microSD, заметки и утилиты", COL_PURPLE},
  {"Диагностика железа", MenuIcon::Diagnostics, "Модули, память и кнопки", COL_GREEN},
  {"Игры", MenuIcon::Games, "Пинг-понг и тетрис", COL_YELLOW},
  {"Настройки", MenuIcon::Settings, "Экран, microSD и Wi-Fi", COL_ACCENT}
};
static constexpr char TITLE[] = "dESPerado OS v" FW_VERSION;
static constexpr MenuControls CONTROLS{"Открыть", nullptr, nullptr};
static int s_menuSel = 0;

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println(slotIdentity);
  Serial.printf("[BOOT] dESPerado OS v%s, mode=%s, reset=%d, PSRAM=%u bytes\n",
                FW_VERSION, SAFE_NO_ELECTROLYTICS ? "SAFE" : "FULL",
                static_cast<int>(esp_reset_reason()), ESP.getPsramSize());
  hwInitAll();
  if (!canvas || !canvas->getBuffer()) return;
  Serial.println("[BOOT] Drawing main menu");
  uiShowMenuCard(TITLE, COL_ACCENT, MAIN_MENU[0], sizeof(MAIN_MENU) / sizeof(MAIN_MENU[0]), 0, CONTROLS);
  Serial.println("[BOOT] Main menu ready");
}

void loop() {
  if (!canvas || !canvas->getBuffer()) {
    delay(1000);
    return;
  }
  const KeyId k = uiChooseMenu(TITLE, COL_ACCENT, MAIN_MENU, s_menuSel, CONTROLS);
  if (k == KEY_OK || k == KEY_RIGHT) {
    inputWaitRelease();
    switch (s_menuSel) {
      case 0: radioAllOff(); appLoRaRun(); radioAllOff(); break;
      case 1: radioAllOff(); appNfcRun();  radioAllOff(); break;
      case 2: appNetRun(); break; // Wi-Fi может оставаться подключённым внутри раздела!
      case 3: radioAllOff(); appIrRun();   radioAllOff(); break;
      case 4: appToolsRun();    break;
      case 5: appDiagRun();     break;
      case 6: appGamesRun(); break;
      case 7: appSettingsRun(); break;
    }
    inputWaitRelease();
  } else {
    inputWaitRelease();
  }
}
