#include "apps.h"
#include "hw_core.h"
#include "net_export.h"
#include <WiFi.h>
#include <WebServer.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

struct WifiItem {
  String ssid;
  String bssid;
  uint8_t mac[6] = {};
  int32_t rssi;
  int32_t ch;
  wifi_auth_mode_t enc;
};

static const char* authStr(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN:          return "OPEN";
    case WIFI_AUTH_WEP:           return "WEP";
    case WIFI_AUTH_WPA_PSK:       return "WPA";
    case WIFI_AUTH_WPA2_PSK:      return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:  return "WPA/2";
    case WIFI_AUTH_WPA3_PSK:      return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/3";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_ENT_192:  return "WPA3-Enterprise";
    default:                      return "?";
  }
}

static bool weakAuth(wifi_auth_mode_t mode) {
  return mode == WIFI_AUTH_OPEN || mode == WIFI_AUTH_WEP ||
         mode == WIFI_AUTH_WPA_PSK || mode == WIFI_AUTH_WPA_WPA2_PSK;
}

static bool canJoin(const WifiItem& item) {
  return !item.ssid.isEmpty() && !item.bssid.isEmpty() &&
         item.enc != WIFI_AUTH_WPA2_ENTERPRISE && item.enc != WIFI_AUTH_WPA3_ENT_192 &&
         item.enc != WIFI_AUTH_WAPI_PSK && item.enc != WIFI_AUTH_MAX;
}

static bool differentAuthForSsid(const WifiItem& item, const std::vector<WifiItem>& list) {
  if (item.ssid.isEmpty()) return false;
  for (const auto& other : list) {
    if (item.ssid == other.ssid && item.enc != other.enc) return true;
  }
  return false;
}

static String networkName(const WifiItem& item) {
  return item.ssid.isEmpty() ? "<скрытая>" : item.ssid;
}

static bool refreshWifiConnection() {
  hw.wifiConnected = WiFi.status() == WL_CONNECTED;
  hw.wifiIp = hw.wifiConnected ? WiFi.localIP().toString() : String();
  return hw.wifiConnected;
}

static bool doWifiScan(std::vector<WifiItem>& list) {
  const bool keepConn = refreshWifiConnection();
  if (!keepConn) {
    radioAllOff();
    if (!WiFi.mode(WIFI_STA)) return false;
    hw.wifiActive = true;
  }
  const int n = WiFi.scanNetworks(false, true, true, 250);
  for (int i = 0; i < n; i++) {
    WifiItem it;
    it.ssid = WiFi.SSID(i);
    it.bssid = WiFi.BSSIDstr(i);
    if (const uint8_t* mac = WiFi.BSSID(i)) memcpy(it.mac, mac, sizeof(it.mac));
    it.rssi = WiFi.RSSI(i);
    it.ch = WiFi.channel(i);
    it.enc = WiFi.encryptionType(i);
    list.push_back(it);
  }
  WiFi.scanDelete();
  if (!keepConn) radioAllOff();
  else refreshWifiConnection();
  return n >= 0;
}

static void saveWifiAudit(const std::vector<WifiItem>& nets) {
  const char* forms[] = { "HTML для браузера", "CSV для таблицы" };
  int sel = 0;
  inputWaitRelease();
  while (true) {
    uiBegin("Экспорт аудита Wi-Fi", COL_ACCENT);
    uiDrawMenuList(forms, 2, sel, 48, 34);
    uiFooter("OK Сохранить на SD · ◀ Назад");
    uiFlush();
    const KeyId key = inputPoll();
    if (key == KEY_LEFT) return;
    if (key == KEY_UP || key == KEY_DOWN) sel = 1 - sel;
    if (key == KEY_OK) break;
    delay(15);
  }
  inputWaitRelease();

  const bool asHtml = sel == 0;
  String report = asHtml
    ? "<!doctype html><html lang=ru><meta charset=utf-8>"
      "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
      "<meta http-equiv=Content-Security-Policy content=\"default-src 'none'; style-src 'unsafe-inline'\">"
      "<title>Аудит Wi-Fi · dESPerado</title><style>"
      "body{font:16px system-ui;margin:2rem;color:#172125}table{border-collapse:collapse}"
      "th,td{text-align:left;padding:.45rem .7rem;border-bottom:1px solid #ccd5d8}"
      "thead{background:#e8f1f1}.warn{color:#8c3600}</style>"
      "<h1>Аудит Wi-Fi · dESPerado</h1><p>Пассивный обзор точек доступа 2,4 ГГц.</p>"
      "<p>OPEN, WEP и WPA первого поколения требуют проверки. Разная защита у точек с одним SSID требует сверки с настройками роутера.</p>"
      "<table><thead><tr><th>SSID<th>BSSID<th>Канал<th>RSSI, dBm<th>Защита<th>Примечание</tr></thead><tbody>"
    : "SSID,BSSID,CH,RSSI,AUTH,NOTES\n";

  for (const auto& it : nets) {
    String note = weakAuth(it.enc) ? "Открытая или устаревшая защита" : "";
    if (differentAuthForSsid(it, nets)) {
      if (note.length()) note += " / ";
      note += "Разная защита при общем SSID";
    }
    if (asHtml) {
      const auto name = netExport::html(networkName(it).c_str());
      report += String("<tr><td>") + name.c_str() + "<td>" + it.bssid + "<td>" + String(it.ch) +
                "<td>" + String(it.rssi) + "<td>" + authStr(it.enc) + "<td class=warn>" + note + "</tr>";
    } else {
      const auto name = netExport::csv(networkName(it).c_str());
      report += String(name.c_str()) + "," + it.bssid + "," + String(it.ch) + "," +
                String(it.rssi) + "," + authStr(it.enc) + "," + note + "\n";
    }
  }
  if (asHtml) report += "</tbody></table></html>";
  const String fn = sdNextFileName(DIR_WIFI, asHtml ? "audit" : "wifi", asHtml ? "html" : "csv");
  if (sdWriteFile(fn, report)) uiToast("Отчёт на microSD", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
  else uiToast("Ошибка записи отчёта", "Проверь карту и место", COL_RED, 1100);
}

static bool connectWifiWithUI(const String& ssid, const String& pass,
                              int32_t channel = 0, const uint8_t* mac = nullptr) {
  radioAllOff();
  if (!WiFi.mode(WIFI_STA)) {
    uiToast("Wi-Fi не запустился", "", COL_RED, 1100);
    return false;
  }
  hw.wifiActive = true;
  WiFi.begin(ssid.c_str(), pass.c_str(), channel, mac);

  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) {
    uiBegin("Подключение Wi-Fi", COL_ACCENT);
    uiTextCenter(92, utf8Clip(ssid, 28), COL_TEXT, u8g2_font_6x13B_t_cyrillic);
    int secs = (millis() - t0) / 1000;
    uiTextCenter(118, "Соединение... " + String(secs) + " / 12 сек", COL_ACCENT);
    int bar = map((int)(millis() - t0), 0, 12000, 10, 220);
    canvas->fillRoundRect(30, 140, 220, 12, 4, COL_CARD);
    canvas->fillRoundRect(30, 140, bar, 12, 4, COL_ACCENT);
    uiFooter("◀ Отмена");
    uiFlush();
    KeyId k = inputPoll();
    if (k == KEY_LEFT) { radioAllOff(); return false; }
    delay(150);
  }

  if (refreshWifiConnection()) {
    prefs.putString("wf_ssid", ssid);
    prefs.putString("wf_pass", pass);
    uiToast("Wi-Fi подключён!", ("IP: " + hw.wifiIp).c_str(), COL_GREEN, 1400);
    return true;
  } else {
    radioAllOff();
    uiToast("Не удалось подключиться", "Проверь пароль / сигнал", COL_RED, 1500);
    return false;
  }
}

// 1. Сканер Wi-Fi + Подключение с экранной клавиатурой!
static void netWifiScanner() {
  uiBegin("Аудит Wi-Fi", COL_ACCENT);
  uiTextCenter(115, "Поиск сетей 2.4 ГГц...", COL_ACCENT, u8g2_font_6x13B_t_cyrillic);
  uiFlush();

  std::vector<WifiItem> nets;
  if (!doWifiScan(nets)) { uiToast("Ошибка сканирования Wi-Fi", "", COL_RED, 1200); return; }
  if (nets.empty()) { uiToast("Сети не найдены", "", COL_YELLOW, 1200); return; }

  int sel = 0;
  while (true) {
    if (nets.empty()) break;
    if (sel >= (int)nets.size()) sel = 0;
    uiBegin("Wi-Fi (" + String(nets.size()) + " сетей)", COL_ACCENT);
    int maxVis = 5;
    int top = (sel >= maxVis) ? (sel - maxVis + 1) : 0;
    for (int i = 0; i < maxVis && (top + i) < (int)nets.size(); i++) {
      int idx = top + i;
      int y = 34 + i * 36;
      bool s = (idx == sel);
      canvas->fillRoundRect(6, y, SCREEN_W - 14, 32, 5, s ? COL_CARD_SEL : COL_CARD);
      canvas->drawRoundRect(6, y, SCREEN_W - 14, 32, 5, s ? COL_ACCENT : COL_BORDER);
      uiText(12, y + 14, utf8Clip(networkName(nets[idx]), 28), s ? COL_TEXT : 0xCE79,
             s ? u8g2_font_6x13B_t_cyrillic : u8g2_font_6x13_t_cyrillic);
      String sub = "CH" + String(nets[idx].ch) + " · " + String(nets[idx].rssi) + " dBm · " + authStr(nets[idx].enc);
      uint16_t rc = nets[idx].rssi > -60 ? COL_GREEN : (nets[idx].rssi > -80 ? COL_YELLOW : COL_MUTED);
      uiText(12, y + 28, sub, rc);
    }
    uiFooter("OK Карточка · ► Экспорт · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel - 1 + (int)nets.size()) % (int)nets.size();
    else if (k == KEY_DOWN) sel = (sel + 1) % (int)nets.size();
    else if (k == KEY_LEFT) break;
    else if (k == KEY_RIGHT) {
      saveWifiAudit(nets);
      inputWaitRelease();
    } else if (k == KEY_OK) {
      const auto it = nets[sel];
      inputWaitRelease();
      while (true) {
        uiBegin("Wi-Fi · Карточка сети", COL_ACCENT);
        canvas->fillRoundRect(8, 36, SCREEN_W - 16, 166, 8, COL_CARD);
        canvas->drawRoundRect(8, 36, SCREEN_W - 16, 166, 8, COL_ACCENT);
        uiText(16, 60, "SSID: " + utf8Clip(networkName(it), 30), COL_TEXT, u8g2_font_6x13B_t_cyrillic);
        uiText(16, 84, "BSSID: " + it.bssid, COL_ACCENT);
        uiText(16, 108, "Канал: " + String(it.ch) + "   Сигнал: " + String(it.rssi) + " dBm", COL_GREEN);
        uiText(16, 132, "Защита: " + String(authStr(it.enc)), weakAuth(it.enc) ? COL_YELLOW : COL_TEXT);
        if (weakAuth(it.enc)) uiText(16, 156, "Открытая или устаревшая защита", COL_YELLOW);
        if (differentAuthForSsid(it, nets)) uiText(16, 180, "У этого SSID разные типы защиты", COL_YELLOW);
        uiFooter(canJoin(it) ? "OK Подключиться · ◀ Назад" : "◀ Назад");
        uiFlush();
        KeyId k2 = inputPoll();
        if (k2 == KEY_LEFT) break;
        if (k2 == KEY_OK && canJoin(it)) {
          String pass = "";
          if (it.ssid == prefs.getString("wf_ssid", "")) pass = prefs.getString("wf_pass", "");
          if (it.enc == WIFI_AUTH_OPEN) {
            connectWifiWithUI(it.ssid, "", it.ch, it.mac);
          } else if (uiKeyboard("Пароль Wi-Fi", pass, 64, true)) {
            connectWifiWithUI(it.ssid, pass, it.ch, it.mac);
          }
          break;
        }
        delay(15);
      }
      inputWaitRelease();
    }
    delay(15);
  }
}

static void netPortScanner() {
  if (!refreshWifiConnection()) { uiToast("Нет Wi-Fi", "Сначала подключись к сети", COL_YELLOW, 1400); return; }
  const IPAddress gateway = WiFi.gatewayIP();
  if (gateway == IPAddress(0, 0, 0, 0)) { uiToast("Нет адреса шлюза", "", COL_YELLOW, 1100); return; }
  const String host = gateway.toString();
  if (!uiConfirm("Проверить порты шлюза?", host.c_str(), "Только свой маршрутизатор")) return;

  const uint16_t ports[] = { 21, 22, 23, 53, 80, 443, 445, 1883, 3389, 8080, 8443 };
  const int N = sizeof(ports) / sizeof(ports[0]);
  std::vector<String> openList;
  bool complete = true;

  for (int i = 0; i < N; i++) {
    if (!refreshWifiConnection() || decodeKeyMv(inputReadMv()) == KEY_LEFT) {
      complete = false;
      inputWaitRelease();
      break;
    }
    uiBegin("TCP Сканер: " + host, COL_ACCENT);
    uiText(12, 54, "Проверка порта " + String(ports[i]) + "/tcp", COL_TEXT);
    int bar = (i + 1) * 250 / N;
    canvas->fillRoundRect(14, 70, 252, 12, 4, COL_CARD);
    canvas->fillRoundRect(14, 70, bar, 12, 4, COL_ACCENT);
    uiText(12, 102, "Открыто портов: " + String(openList.size()), COL_GREEN);
    for (size_t j = 0; j < min(openList.size(), (size_t)5); j++) {
      uiText(16, 124 + j * 16, openList[j], COL_GREEN);
    }
    uiFooter("◀ Отмена");
    uiFlush();

    WiFiClient cl;
    if (cl.connect(gateway, ports[i], 260)) {
      openList.push_back(String(ports[i]) + "/tcp · соединение принято");
      cl.stop();
    }
  }

  unsigned int offset = 0;
  const unsigned int visible = 8;
  while (true) {
    uiBegin("Порты: " + host, COL_ACCENT);
    if (!complete) uiText(12, 45, "Проверка прервана", COL_YELLOW);
    if (openList.empty()) {
      uiTextCenter(114, "Соединения не приняты", COL_MUTED, u8g2_font_6x13B_t_cyrillic);
    } else {
      for (unsigned int i = 0; i < visible && offset + i < openList.size(); i++) {
        uiText(12, 65 + i * 17, openList[offset + i], COL_GREEN);
      }
    }
    uiFooter("▲▼ Строки · OK На SD · ◀ Назад");
    uiFlush();
    KeyId k = inputPoll();
    if (k == KEY_LEFT) break;
    if (k == KEY_UP && offset > 0) offset--;
    if (k == KEY_DOWN && offset + visible < openList.size()) offset++;
    if (k == KEY_OK && !openList.empty()) {
      String txt = "GATEWAY=" + host + "\n";
      txt += complete ? "COMPLETE=yes\n" : "COMPLETE=no\n";
      for (auto& s : openList) txt += s + "\n";
      String fn = sdNextFileName(DIR_WIFI, "ports", "txt");
      if (sdWriteFile(fn, txt)) uiToast("Сохранено!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1000);
      else uiToast("Ошибка записи", "Проверь карту и место", COL_RED, 1000);
    }
    delay(15);
  }
}

static const char* const WEB_FOLDERS[] = { DIR_LORA, DIR_NFC, DIR_WIFI, DIR_IR, DIR_NOTES };

static void netWebFileManager() {
  if (!hw.sdReady && !sdMount()) { uiToast("Нет microSD", "Вставь карту FAT32", COL_RED, 1400); return; }

  radioAllOff();
  if (!WiFi.mode(WIFI_AP)) { uiToast("Ошибка Wi-Fi", "", COL_RED, 1200); return; }
  hw.wifiActive = true;
  char password[17];
  snprintf(password, sizeof(password), "%08lx%08lx",
           (unsigned long)esp_random(), (unsigned long)esp_random());
  const char* ssid = "dESPerado-SD";
  if (!WiFi.softAP(ssid, password, 1, false, 1)) {
    radioAllOff();
    uiToast("Точка доступа не запустилась", "", COL_RED, 1200);
    return;
  }

  const IPAddress ip = WiFi.softAPIP();
  WebServer server(ip, 80);
  uint32_t reqCount = 0;
  constexpr unsigned long sessionMs = 5 * 60 * 1000UL;
  const unsigned long started = millis();
  unsigned long lastDraw = started - 1000;

  server.on("/", HTTP_GET, [&]() {
    reqCount++;
    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'");
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server.send(200, "text/html; charset=utf-8", "");
    server.sendContent("<!doctype html><html lang=ru><meta charset=utf-8>"
                       "<meta name=viewport content=\"width=device-width, initial-scale=1\">"
                       "<title>dESPerado · microSD</title><style>"
                       "body{font:16px system-ui;margin:2rem;color:#172125}li{margin:.4rem 0}"
                       "</style><h1>Файлы microSD</h1><p>До 80 файлов в каждой папке. "
                       "Отчёты audit_*.html открываются в браузере после скачивания.</p>");
    for (const char* dir : WEB_FOLDERS) {
      server.sendContent(String("<h2>") + dir + "</h2><ul>");
      for (const auto& file : sdListFiles(dir, 80)) {
        if (!netExport::visibleFileName(file.c_str())) continue;
        const auto href = netExport::url((String(dir) + "/" + file).c_str());
        const auto label = netExport::html(file.c_str());
        server.sendContent(String("<li><a href=\"/dl?f=") + href.c_str() + "\">" + label.c_str() + "</a></li>");
      }
      server.sendContent("</ul>");
    }
    server.sendContent("</html>");
    server.sendContent("");
  });

  server.on("/dl", HTTP_GET, [&]() {
    const String path = server.arg("f");
    const int slash = path.lastIndexOf('/');
    const String filename = path.substring(slash + 1);
    if (slash < 0 || path.length() > 280 ||
        !netExport::visibleFileName(std::string(filename.c_str(), filename.length()))) {
      server.send(400, "text/plain", "bad file name");
      return;
    }
    const String dir = path.substring(0, slash);
    bool allowed = false;
    for (const char* folder : WEB_FOLDERS) {
      if (dir == folder) { allowed = true; break; }
    }
    if (!allowed) { server.send(403, "text/plain", "forbidden"); return; }
    reqCount++;
    digitalWrite(PIN_TFT_CS, HIGH);
    File file = SD.open(path, FILE_READ);
    if (!file || file.isDirectory()) {
      file.close();
      digitalWrite(PIN_SD_CS, HIGH);
      server.send(404, "text/plain", "not found");
      return;
    }
    const auto name = netExport::url(filename.c_str());
    server.sendHeader("Cache-Control", "no-store");
    server.sendHeader("X-Content-Type-Options", "nosniff");
    server.sendHeader("Content-Disposition", String("attachment; filename*=UTF-8''") + name.c_str());
    server.streamFile(file, "application/octet-stream");
    file.close();
    digitalWrite(PIN_SD_CS, HIGH);
  });

  server.begin();
  while (millis() - started < sessionMs) {
    server.handleClient();
    if (millis() - lastDraw >= 1000) {
      lastDraw = millis();
      uiBegin("Веб-менеджер SD (HTTP)", COL_GREEN);
      canvas->fillRoundRect(10, 38, SCREEN_W - 20, 162, 8, COL_CARD);
      canvas->drawRoundRect(10, 38, SCREEN_W - 20, 162, 8, COL_GREEN);
      uiTextCenter(64, String("Wi-Fi: ") + ssid, COL_GREEN);
      uiTextCenter(91, String("Пароль: ") + password, COL_TEXT);
      uiTextCenter(119, "http://" + ip.toString() + "/", COL_ACCENT, u8g2_font_10x20_t_cyrillic);
      uiTextCenter(151, "Клиенты: " + String(WiFi.softAPgetStationNum()) + " · Запросы: " + String(reqCount), COL_MUTED);
      const unsigned long elapsed = min(millis() - started, sessionMs);
      uiTextCenter(177, "До закрытия: " + String((sessionMs - elapsed) / 1000) + " с", COL_YELLOW);
      uiFooter("◀ Остановить сервер");
      uiFlush();
    }
    if (inputPoll() == KEY_LEFT) break;
    delay(5);
  }
  server.stop();
  radioAllOff();
}

static void netConnectedTools() {
  if (!refreshWifiConnection()) {
    String savedSsid = prefs.getString("wf_ssid", "");
    String savedPass = prefs.getString("wf_pass", "");
    if (savedSsid.length() > 0) {
      connectWifiWithUI(savedSsid, savedPass);
    }
    if (!hw.wifiConnected) {
      uiToast("Нет Wi-Fi", "Выбери сеть в Сканере Wi-Fi", COL_YELLOW, 1500);
      return;
    }
  }

  const char* items[] = {
    "Проверка TCP-портов шлюза",
    "Отключить Wi-Fi (экономия)"
  };
  int sel = 0;
  while (refreshWifiConnection()) {
    uiBegin("Wi-Fi · Утилиты", COL_GREEN);
    uiDrawMenuList(items, 2, sel, 36, 30);
    canvas->fillRoundRect(8, 134, SCREEN_W - 16, 76, 6, COL_CARD);
    canvas->drawRoundRect(8, 134, SCREEN_W - 16, 76, 6, COL_BORDER);
    uiText(14, 154, "Сеть: " + utf8Clip(WiFi.SSID(), 26), COL_TEXT);
    uiText(14, 174, "IP: " + hw.wifiIp + "  GW: " + WiFi.gatewayIP().toString(), COL_ACCENT);
    uiText(14, 194, "RSSI: " + String(WiFi.RSSI()) + " dBm", COL_GREEN);
    uiFooter("▲▼ Выбор · OK Вход · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP || k == KEY_DOWN) sel = 1 - sel;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK || k == KEY_RIGHT) {
      inputWaitRelease();
      if (sel == 0) netPortScanner();
      else { radioAllOff(); uiToast("Wi-Fi отключён", "", COL_YELLOW, 900); break; }
      inputWaitRelease();
    }
    delay(15);
  }
}

// 3. Загруженность каналов 1–13 (280x240)
static void netChannelChart() {
  while (true) {
    uiBegin("Wi-Fi · Каналы 1–13", COL_ACCENT);
    uiTextCenter(115, "Анализ каналов 1–13...", COL_ACCENT, u8g2_font_6x13B_t_cyrillic);
    uiFlush();

    std::vector<WifiItem> nets;
    if (!doWifiScan(nets)) { uiToast("Ошибка сканирования Wi-Fi", "", COL_RED, 1200); return; }
    int counts[14] = {0};
    for (auto& it : nets) if (it.ch >= 1 && it.ch <= 13) counts[it.ch]++;
    int maxC = 1;
    for (int c = 1; c <= 13; c++) {
      if (counts[c] > maxC) maxC = counts[c];
    }

    uiBegin("Wi-Fi · Каналы 1–13", COL_ACCENT);
    uiText(8, 44, "Видимых точек доступа: " + String(nets.size()), COL_GREEN);

    int gx = 10, gy = 54, gw = 260, gh = 140;
    canvas->fillRect(gx, gy, gw, gh, COL_CARD);
    canvas->drawRect(gx, gy, gw, gh, COL_BORDER);
    int bw = gw / 13;
    for (int c = 1; c <= 13; c++) {
      int h = (counts[c] == 0) ? 2 : max(10, counts[c] * (gh - 20) / maxC);
      int bx = gx + 3 + (c - 1) * bw;
      uint16_t col = counts[c] == 0 ? COL_GREEN : (counts[c] <= 2 ? COL_ACCENT : (counts[c] <= 4 ? COL_YELLOW : COL_RED));
      canvas->fillRect(bx, gy + gh - h, bw - 3, h, col);
      if (counts[c] > 0) uiText(bx + 3, gy + gh - h - 3, String(counts[c]), COL_TEXT);
      uiText(bx + (c < 10 ? 4 : 1), gy + gh + 14, String(c), COL_MUTED);
    }
    uiFooter("OK Обновить · ◀ Назад");
    uiFlush();

    bool ex = false;
    while (true) {
      KeyId k = inputPoll();
      if (k == KEY_LEFT) { ex = true; break; }
      if (k == KEY_OK) break;
      delay(15);
    }
    if (ex) break;
  }
}

struct FrameCounts {
  uint32_t total = 0, beacon = 0, probe = 0, data = 0, disconnect = 0;
};

static portMUX_TYPE s_monitorLock = portMUX_INITIALIZER_UNLOCKED;
static FrameCounts s_frames;
static uint8_t s_observedChannel = 0;

static void countWifiFrames(void* data, wifi_promiscuous_pkt_type_t type) {
  if (!data || (type != WIFI_PKT_DATA && type != WIFI_PKT_MGMT)) return;
  const auto* pkt = static_cast<const wifi_promiscuous_pkt_t*>(data);
  if (pkt->rx_ctrl.sig_len < 2) return;
  const uint8_t subtype = type == WIFI_PKT_MGMT ? pkt->payload[0] : 0;
  portENTER_CRITICAL(&s_monitorLock);
  if (pkt->rx_ctrl.channel == s_observedChannel) {
    s_frames.total++;
    if (type == WIFI_PKT_DATA) s_frames.data++;
    else if (subtype == 0x80) s_frames.beacon++;
    else if (subtype == 0x40 || subtype == 0x50) s_frames.probe++;
    else if (subtype == 0xC0 || subtype == 0xA0) s_frames.disconnect++;
  }
  portEXIT_CRITICAL(&s_monitorLock);
}

static void resetFrameCounts(uint8_t channel) {
  portENTER_CRITICAL(&s_monitorLock);
  s_observedChannel = channel;
  s_frames = {};
  portEXIT_CRITICAL(&s_monitorLock);
}

static void netFrameMonitor() {
  radioAllOff();
  if (!WiFi.mode(WIFI_STA)) { uiToast("Ошибка Wi-Fi", "", COL_RED, 1200); return; }
  hw.wifiActive = true;
  wifi_country_t country{};
  const bool knownCountry = esp_wifi_get_country(&country) == ESP_OK &&
                            country.schan >= 1 && country.schan <= 13 && country.nchan > 0;
  const int first = knownCountry ? country.schan : 1;
  const int last = knownCountry ? min(13, country.schan + country.nchan - 1) : 11;
  int ch = constrain(6, first, last);
  bool hop = false;
  const wifi_promiscuous_filter_t filter = { WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA };
  resetFrameCounts(ch);
  if (esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
      esp_wifi_set_promiscuous_filter(&filter) != ESP_OK ||
      esp_wifi_set_promiscuous_rx_cb(&countWifiFrames) != ESP_OK ||
      esp_wifi_set_promiscuous(true) != ESP_OK) {
    esp_wifi_set_promiscuous_rx_cb(nullptr);
    radioAllOff();
    uiToast("Монитор Wi-Fi недоступен", "", COL_RED, 1200);
    return;
  }

  FrameCounts previous;
  unsigned long lastDraw = millis(), lastHop = lastDraw;
  bool loggedAlert = false;
  auto setChannel = [&](int channel) {
    if (esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK) return false;
    ch = channel;
    resetFrameCounts(ch);
    previous = {};
    loggedAlert = false;
    lastHop = lastDraw = millis();
    return true;
  };

  while (true) {
    if (hop && millis() - lastHop >= 1800) {
      if (!setChannel(ch == last ? first : ch + 1)) hop = false;
    }
    const unsigned long now = millis();
    const unsigned long elapsed = now - lastDraw;
    if (elapsed >= 500) {
      portENTER_CRITICAL(&s_monitorLock);
      const FrameCounts counts = s_frames;
      portEXIT_CRITICAL(&s_monitorLock);
      const uint32_t pps = (counts.total - previous.total) * 1000ULL / elapsed;
      const uint32_t dps = (counts.disconnect - previous.disconnect) * 1000ULL / elapsed;
      previous = counts;
      lastDraw = now;
      if (dps > 5 && !loggedAlert) {
        loggedAlert = true;
        sdAppendFile(String(DIR_WIFI) + "/ids_alerts.txt",
                     String(now / 1000) + "s|DEAUTH_BURST|CH=" + String(ch) + "|RATE=" + String(dps) + "/s");
      } else if (dps <= 2) {
        loggedAlert = false;
      }

      uiBegin("Монитор Wi-Fi · CH" + String(ch), dps > 5 ? COL_YELLOW : COL_ACCENT);
      uiText(14, 53, "Кадров в секунду: " + String(pps), COL_ACCENT);
      uiText(14, 73, hop ? "Автоперебор каналов" : "Фиксированный канал", COL_MUTED);
      uiText(14, 100, dps > 5 ? "Всплеск кадров отключения" : "Отключений в секунду: " + String(dps),
             dps > 5 ? COL_YELLOW : COL_TEXT);
      uiText(14, 126, "Маяки: " + String(counts.beacon), COL_GREEN);
      uiText(14, 148, "Поиск (Probe): " + String(counts.probe), COL_ACCENT);
      uiText(14, 170, "Data (счётчик): " + String(counts.data), COL_MUTED);
      uiText(14, 192, "Deauth / Disassoc: " + String(counts.disconnect), COL_TEXT);
      uiFooter("▲▼ Канал · ► Перебор · OK Сброс · ◀ Выход");
      uiFlush();
    }

    const KeyId key = inputPoll();
    if (key == KEY_LEFT) break;
    if (key == KEY_RIGHT) { hop = !hop; lastHop = millis(); }
    else if (key == KEY_UP || key == KEY_DOWN) {
      hop = false;
      const int channel = key == KEY_UP ? (ch == last ? first : ch + 1) : (ch == first ? last : ch - 1);
      if (!setChannel(channel)) uiToast("Канал недоступен", "", COL_YELLOW, 900);
    } else if (key == KEY_OK) {
      resetFrameCounts(ch);
      previous = {};
      loggedAlert = false;
      lastHop = lastDraw = millis();
    }
    delay(15);
  }
  esp_wifi_set_promiscuous(false);
  esp_wifi_set_promiscuous_rx_cb(nullptr);
  radioAllOff();
}

// 5. Сканер BLE + Поиск конкретного устройства (RSSI-радар приближения!)
struct BleItem { String name; String addr; int rssi; };

static void bleRadar(const String& targetAddr, const String& targetName) {
  BLEScan* scan = BLEDevice::getScan();
  scan->setActiveScan(false);
  int lastRssi = -100;
  bool seen = false;

  while (true) {
    uiBegin("BLE Радар · Поиск", COL_ACCENT);
    uiText(10, 44, utf8Clip(targetName, 22) + " (" + targetAddr + ")", COL_MUTED);
    if (seen) {
      uint16_t rc = lastRssi > -60 ? COL_GREEN : (lastRssi > -80 ? COL_YELLOW : COL_ORANGE);
      uiTextCenter(94, String(lastRssi) + " dBm", rc, u8g2_font_10x20_t_cyrillic);
      uiTextCenter(122, lastRssi > -60 ? "Сильный сигнал" :
                        lastRssi > -80 ? "Средний сигнал" : "Слабый сигнал", rc);
      int w = constrain(map(lastRssi, -100, -40, 8, 240), 8, 240);
      canvas->fillRoundRect(20, 144, 240, 22, 6, COL_CARD);
      canvas->fillRoundRect(20, 144, w, 22, 6, rc);
    } else {
      uiTextCenter(112, "Поиск сигнала метки...", COL_MUTED, u8g2_font_6x13B_t_cyrillic);
    }
    uiFooter("◀ Выход (держи при скане)");
    uiFlush();

    BLEScanResults res = scan->start(1, false);
    seen = false;
    for (int i = 0; i < res.getCount(); i++) {
      BLEAdvertisedDevice d = res.getDevice(i);
      if (String(d.getAddress().toString().c_str()) == targetAddr) {
        lastRssi = d.getRSSI();
        seen = true;
        break;
      }
    }
    scan->clearResults();

    if (decodeKeyMv(inputReadMv()) == KEY_LEFT || inputPoll() == KEY_LEFT) {
      scan->stop();
      break;
    }
  }
}

static void netBleScanner() {
  radioAllOff();
  uiBegin("BLE · Сканирование", COL_ACCENT);
  uiTextCenter(114, "Поиск BLE устройств (3 сек)...", COL_ACCENT, u8g2_font_6x13B_t_cyrillic);
  uiFlush();

  // Инициализируем BLE один раз (фикс утечек/падений при повторном входе!)
  if (!hw.bleInited) {
    BLEDevice::init("");
    hw.bleInited = true;
  }
  BLEScan* scan = BLEDevice::getScan();
  scan->setActiveScan(false);
  scan->setInterval(100);
  scan->setWindow(99);
  BLEScanResults results = scan->start(3, false);

  std::vector<BleItem> devs;
  for (int i = 0; i < results.getCount(); i++) {
    BLEAdvertisedDevice d = results.getDevice(i);
    BleItem it;
    it.name = d.haveName() ? String(d.getName().c_str()) : "<без имени>";
    it.addr = String(d.getAddress().toString().c_str());
    it.rssi = d.getRSSI();
    devs.push_back(it);
  }
  scan->clearResults();

  if (devs.empty()) { uiToast("BLE не найдены", "Поблизости тихо", COL_YELLOW, 1200); return; }

  int sel = 0;
  while (true) {
    uiBegin("BLE (" + String(devs.size()) + " устр.)", COL_ACCENT);
    int maxVis = 5;
    int top = (sel >= maxVis) ? (sel - maxVis + 1) : 0;
    for (int i = 0; i < maxVis && (top + i) < (int)devs.size(); i++) {
      int idx = top + i;
      int y = 34 + i * 36;
      bool s = (idx == sel);
      canvas->fillRoundRect(6, y, SCREEN_W - 14, 32, 5, s ? COL_CARD_SEL : COL_CARD);
      canvas->drawRoundRect(6, y, SCREEN_W - 14, 32, 5, s ? COL_ACCENT : COL_BORDER);
      uiText(12, y + 14, utf8Clip(devs[idx].name, 26), s ? COL_TEXT : 0xCE79);
      uiText(12, y + 28, devs[idx].addr + " · " + String(devs[idx].rssi) + " dBm", COL_MUTED);
    }
    uiFooter("OK Радар · ► CSV на SD · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel - 1 + (int)devs.size()) % (int)devs.size();
    else if (k == KEY_DOWN) sel = (sel + 1) % (int)devs.size();
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK) {
      inputWaitRelease();
      bleRadar(devs[sel].addr, devs[sel].name);
      inputWaitRelease();
    } else if (k == KEY_RIGHT) {
      String txt = "NAME,MAC,RSSI\n";
      for (const auto& d : devs) {
        const auto name = netExport::csv(d.name.c_str());
        txt += String(name.c_str()) + "," + d.addr + "," + String(d.rssi) + "\n";
      }
      String fn = sdNextFileName(DIR_WIFI, "ble", "csv");
      if (sdWriteFile(fn, txt)) uiToast("BLE сохранён!", fn.substring(fn.lastIndexOf('/') + 1).c_str(), COL_GREEN, 1100);
      else uiToast("Ошибка SD", "Нет карты", COL_RED, 1100);
    }
    delay(15);
  }
}

void appNetRun() {
  const char* items[] = {
    "Аудит Wi-Fi / подключение",
    "Утилиты маршрутизатора",
    "Веб-доступ к microSD",
    "Точки доступа по каналам",
    "Монитор кадров отключения",
    "Сканер BLE + Поиск маяка"
  };
  const int count = sizeof(items) / sizeof(items[0]);
  int sel = 0;
  while (true) {
    uiBegin("Сети Wi-Fi и BLE", COL_ACCENT);
    uiDrawMenuList(items, count, sel, 32, 27);
    if (refreshWifiConnection()) {
      uiText(10, 211, "Подключён: " + hw.wifiIp, COL_GREEN);
    } else {
      uiText(10, 211, "Wi-Fi отключён от сети", COL_MUTED);
    }
    uiFooter("▲▼ Выбор · OK Вход · ◀ Назад");
    uiFlush();

    KeyId k = inputPoll();
    if (k == KEY_UP) sel = (sel + count - 1) % count;
    else if (k == KEY_DOWN) sel = (sel + 1) % count;
    else if (k == KEY_LEFT) break;
    else if (k == KEY_OK || k == KEY_RIGHT) {
      inputWaitRelease();
      if (sel == 0) netWifiScanner();
      else if (sel == 1) netConnectedTools();
      else if (sel == 2) netWebFileManager();
      else if (sel == 3) netChannelChart();
      else if (sel == 4) netFrameMonitor();
      else if (sel == 5) netBleScanner();
      inputWaitRelease();
    }
    delay(15);
  }
  radioAllOff();
}
