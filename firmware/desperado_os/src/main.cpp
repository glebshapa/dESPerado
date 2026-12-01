#include <Arduino.h>
#include <esp_system.h>
#include "config.h"
#include "hw_core.h"
#include "apps.h"

static const char* MAIN_MENU[] = {
  "1. LoRa 868 МГц (Чат/Спектр)",
  "2. NFC / RFID 13.56 (PN532)",
  "3. Сети Wi-Fi / BLE / WebSD",
  "4. ИК-пульт (приём / передача)",
  "5. Файлы SD и Инструменты",
  "6. Диагностика железа",
  "7. Настройки"
};
static const int MAIN_COUNT = sizeof(MAIN_MENU) / sizeof(MAIN_MENU[0]);
static int s_menuSel = 0;

static void drawMainMenu() {
  uiBegin("dESPerado OS v" FW_VERSION, COL_ACCENT);
  uiDrawMenuList(MAIN_MENU, MAIN_COUNT, s_menuSel, 34, 26);
  uiFooter("▲▼ Выбор · OK/► Вход");
  uiFlush();
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("[BOOT] dESPerado OS v%s, mode=%s, reset=%d, PSRAM=%u bytes\n",
                FW_VERSION, SAFE_NO_ELECTROLYTICS ? "SAFE" : "FULL",
                static_cast<int>(esp_reset_reason()), ESP.getPsramSize());
  hwInitAll();
  if (!canvas || !canvas->getBuffer()) return;
  Serial.println("[BOOT] Drawing main menu");
  drawMainMenu();
  Serial.println("[BOOT] Main menu ready");
}

void loop() {
  if (!canvas || !canvas->getBuffer()) {
    delay(1000);
    return;
  }
  KeyId k = inputPoll();
  if (k == KEY_UP) {
    s_menuSel = (s_menuSel - 1 + MAIN_COUNT) % MAIN_COUNT;
    drawMainMenu();
  } else if (k == KEY_DOWN) {
    s_menuSel = (s_menuSel + 1) % MAIN_COUNT;
    drawMainMenu();
  } else if (k == KEY_OK || k == KEY_RIGHT) {
    inputWaitRelease();
    switch (s_menuSel) {
      case 0: radioAllOff(); appLoRaRun(); radioAllOff(); break;
      case 1: radioAllOff(); appNfcRun();  radioAllOff(); break;
      case 2: appNetRun(); break; // Wi-Fi может оставаться подключённым внутри раздела!
      case 3: radioAllOff(); appIrRun();   radioAllOff(); break;
      case 4: appToolsRun();    break;
      case 5: appDiagRun();     break;
      case 6: appSettingsRun(); break;
    }
    inputWaitRelease();
    drawMainMenu();
  }
  delay(10);
}
