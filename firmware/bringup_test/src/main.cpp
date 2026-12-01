#include <Arduino.h>
#include <SPI.h>
#include <Wire.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_system.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include "../../common/pn532_uid.h"
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>
#include "pins.h"

// Shared SPI2 for TFT + microSD; Dedicated SPI3 for SX1276
SPIClass spi2(FSPI);
SPIClass spi3(HSPI);

Adafruit_ST7789 tft(&spi2, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
Adafruit_PN532 nfc(PIN_PN532_IRQ, -1, &Wire);
IRrecv irrecv(PIN_IR_RX, 1024, 15, true);
IRsend irsend(PIN_IR_TX);
decode_results irResults;

struct TestStatus {
  bool psram = false;
  bool tft = false;
  bool sd = false;
  bool sdInserted = false;
  bool pn532 = false;
  bool sx1276 = false;
  bool irRxIdleOk = false;
  bool wifi = false;
  int wifiCount = 0;
  uint8_t sxVer = 0;
  int sxRssi = 0;
  uint32_t pnVer = 0;
  int keyIdleMv = 0;
  int keyLastMv = 0;
  String lastUid = "-";
  String lastIr = "-";
} st;

const char* resetReasonStr(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "POWERON";
    case ESP_RST_SW:       return "SW_RESET";
    case ESP_RST_PANIC:    return "PANIC";
    case ESP_RST_BROWNOUT: return "BROWNOUT (voltage sag!)";
    case ESP_RST_EXT:      return "EXT_RESET";
    case ESP_RST_WDT:      return "WDT";
    default:               return "OTHER";
  }
}

// --- Low-level safe SX1276 SPI3 helpers (NO high-power TX!) ---
uint8_t sxReadReg(uint8_t addr) {
  spi3.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_LORA_CS, LOW);
  spi3.transfer(addr & 0x7F);
  uint8_t val = spi3.transfer(0x00);
  digitalWrite(PIN_LORA_CS, HIGH);
  spi3.endTransaction();
  return val;
}

void sxWriteReg(uint8_t addr, uint8_t val) {
  spi3.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_LORA_CS, LOW);
  spi3.transfer(addr | 0x80);
  spi3.transfer(val);
  digitalWrite(PIN_LORA_CS, HIGH);
  spi3.endTransaction();
}

int readKeyMv() {
  uint32_t acc = 0;
  for (int i = 0; i < 16; i++) {
    acc += analogReadMilliVolts(PIN_AD_KEYS);
    delayMicroseconds(200);
  }
  return (int)(acc / 16);
}

void drawDashboard() {
  tft.fillScreen(ST77XX_BLACK);
  tft.setTextWrap(false);

  tft.fillRect(0, 0, 240, 30, ST77XX_BLUE);
  tft.setTextColor(ST77XX_WHITE);
  tft.setTextSize(2);
  tft.setCursor(10, 7);
  tft.print("dESPerado TEST");

  auto row = [](int y, const char* name, bool ok, const String& info, bool warn = false) {
    tft.setTextSize(1);
    tft.setCursor(8, y);
    tft.setTextColor(ST77XX_WHITE);
    tft.print(name);
    tft.setCursor(86, y);
    if (warn) {
      tft.setTextColor(ST77XX_YELLOW);
      tft.print("[INFO] ");
    } else {
      tft.setTextColor(ok ? ST77XX_GREEN : ST77XX_RED);
      tft.print(ok ? "[OK]   " : "[FAIL] ");
    }
    tft.setTextColor(0xCE79);
    tft.print(info);
  };

  row(42,  "PSRAM:",  st.psram,      String(ESP.getPsramSize() / 1048576) + "MB / Fl:" + String(ESP.getFlashChipSize() / 1048576) + "MB");
  row(64,  "TFT:",    st.tft,        "ST7789 240x280");
  row(86,  "SD:",     st.sd,         st.sdInserted ? (st.sd ? "R/W OK" : "Mount err") : "No card", !st.sdInserted);
  row(108, "SX1276:", st.sx1276,     "v0x" + String(st.sxVer, HEX) + " RSSI:" + String(st.sxRssi));
  row(130, "PN532:",  st.pn532,      st.pn532 ? ("v" + String((st.pnVer>>16)&0xFF) + "." + String((st.pnVer>>8)&0xFF)) : "Not found");
  row(152, "IR RX:",  st.irRxIdleOk, st.irRxIdleOk ? "Idle HIGH" : "Stuck LOW");
  row(174, "WiFi:",   st.wifi,       String(st.wifiCount) + " nets");

  tft.drawFastHLine(6, 194, 228, 0x4208);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(8, 204); tft.print("KEY mV: "); tft.setTextColor(ST77XX_WHITE); tft.print(st.keyLastMv);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(8, 224); tft.print("NFC:    "); tft.setTextColor(ST77XX_WHITE); tft.print(st.lastUid);
  tft.setTextColor(ST77XX_CYAN);
  tft.setCursor(8, 244); tft.print("IR:     "); tft.setTextColor(ST77XX_WHITE); tft.print(st.lastIr);
  tft.setTextColor(0x8410);
  tft.setCursor(8, 266); tft.print("Safe mode (no E1-E4 caps)");
}

void updateLiveArea() {
  tft.fillRect(58, 200, 180, 60, ST77XX_BLACK);
  tft.setTextSize(1);
  tft.setTextColor(ST77XX_WHITE);
  tft.setCursor(58, 204); tft.print(st.keyLastMv); tft.print(" mV");
  tft.setCursor(58, 224); tft.print(st.lastUid);
  tft.setCursor(58, 244); tft.print(st.lastIr);
}

void runAllTests() {
  Serial.println("\n==========================================");
  Serial.println("  dESPerado Rev 1.1 — SAFE BRING-UP TEST  ");
  Serial.println("  (NO E1-E4 caps: low-power sequential!)  ");
  Serial.println("==========================================");

  // 1. MCU / Flash / Octal PSRAM / Reset Reason
  esp_reset_reason_t rr = esp_reset_reason();
  Serial.printf("[1/8] ESP32-S3 Core:\n");
  Serial.printf("      Reset reason : %s\n", resetReasonStr(rr));
  Serial.printf("      Chip         : %s rev %d (%d cores, %d MHz)\n",
                ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(), ESP.getCpuFreqMHz());
  Serial.printf("      Flash        : %u MB\n", ESP.getFlashChipSize() / (1024 * 1024));
  st.psram = psramFound() && (ESP.getPsramSize() >= 4 * 1024 * 1024);
  Serial.printf("      PSRAM        : %s (%u bytes) -> %s\n",
                psramFound() ? "FOUND" : "MISSING", ESP.getPsramSize(),
                st.psram ? "PASS (GPIO35-37 clean!)" : "FAIL");
  delay(100);

  // 2. TFT ST7789v3 on SPI2
  Serial.println("[2/8] TFT ST7789v3 (SPI2: SCK=12, MOSI=11, CS=10, DC=14, RST=21, BLK=47):");
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_TFT_BLK, 0);
  ledcWrite(0, 150); // ~60% brightness — low current, clear display
  tft.init(240, 280);
  tft.setRotation(0);
  tft.fillScreen(ST77XX_RED);   delay(200);
  tft.fillScreen(ST77XX_GREEN); delay(200);
  tft.fillScreen(ST77XX_BLUE);  delay(200);
  tft.fillScreen(ST77XX_BLACK);
  st.tft = true;
  Serial.println("      Initialized 240x280, flashed R->G->B, BLK PWM=60% -> OK (check visually)");
  delay(100);

  // 3. microSD on shared SPI2
  Serial.println("[3/8] microSD (SPI2 shared: CLK=12, MOSI=11, MISO=13, CS=9):");
  digitalWrite(PIN_TFT_CS, HIGH);
  if (!SD.begin(PIN_SD_CS, spi2, 4000000)) {
    st.sdInserted = false;
    st.sd = false;
    Serial.println("      [INFO] SD.begin failed — either no FAT32 card inserted or check CS/MISO/CLK/MOSI");
  } else {
    st.sdInserted = true;
    uint8_t cardType = SD.cardType();
    if (cardType == CARD_NONE) {
      st.sdInserted = false;
      st.sd = false;
      Serial.println("      [INFO] No microSD card inserted");
    } else {
      uint64_t cardMB = SD.cardSize() / (1024ULL * 1024ULL);
      Serial.printf("      Card detected: type=%d, size=%llu MB\n", cardType, cardMB);
      File f = SD.open("/desperado_test.txt", FILE_WRITE);
      bool wOk = false, rOk = false;
      if (f) {
        f.println("dESPerado_OK_123");
        f.close();
        wOk = true;
      }
      File fr = SD.open("/desperado_test.txt", FILE_READ);
      if (fr) {
        String s = fr.readStringUntil('\n');
        s.trim();
        fr.close();
        rOk = (s == "dESPerado_OK_123");
      }
      st.sd = wOk && rOk;
      Serial.printf("      Write=%s, ReadVerify=%s -> %s\n", wOk?"OK":"FAIL", rOk?"OK":"FAIL", st.sd?"PASS":"FAIL");
    }
  }
  digitalWrite(PIN_SD_CS, HIGH);
  delay(100);

  // 4. SX1276 (LoRa 868 MHz) on dedicated SPI3 — SAFE RX-ONLY / REGISTER TEST!
  Serial.println("[4/8] SX1276 LoRa (SPI3: SCK=4, MISO=5, MOSI=6, NSS=7, RST=15, DIO0=16, DIO1=17):");
  pinMode(PIN_LORA_RST, OUTPUT);
  pinMode(PIN_LORA_DIO0, INPUT);
  pinMode(PIN_LORA_DIO1, INPUT);
  digitalWrite(PIN_LORA_RST, LOW);  delay(10);
  digitalWrite(PIN_LORA_RST, HIGH); delay(20);

  st.sxVer = sxReadReg(0x42); // RegVersion — must be 0x12 for SX1276!
  // Put into LoRa Sleep mode (0x80) to safely test R/W on frequency register 0x06
  sxWriteReg(0x01, 0x80);
  delay(5);
  uint8_t origFrMsb = sxReadReg(0x06);
  sxWriteReg(0x06, 0xD9); // 868 MHz MSB
  uint8_t readBack = sxReadReg(0x06);
  // Enter LoRa RX Continuous (0x85) briefly (~12 mA) to check RSSI noise floor
  sxWriteReg(0x01, 0x85);
  delay(20);
  uint8_t rawRssi = sxReadReg(0x1B);
  st.sxRssi = -157 + (int)rawRssi;
  int dio0 = digitalRead(PIN_LORA_DIO0);
  int dio1 = digitalRead(PIN_LORA_DIO1);
  // Return immediately to SLEEP (0x80) for ultra-low power!
  sxWriteReg(0x06, origFrMsb);
  sxWriteReg(0x01, 0x80);

  st.sx1276 = (st.sxVer == 0x12) && (readBack == 0xD9);
  Serial.printf("      RegVersion(0x42)=0x%02X (expect 0x12), MOSI/MISO RW=0x%02X (expect 0xD9)\n", st.sxVer, readBack);
  Serial.printf("      RX RSSI=%d dBm, DIO0=%d, DIO1=%d (returned to SLEEP) -> %s\n",
                st.sxRssi, dio0, dio1, st.sx1276 ? "PASS" : "FAIL");
  delay(100);

  // 5. PN532 V3 on I2C0 (SDA=8, SCL=18, IRQ=41)
  Serial.println("[5/8] PN532 V3 NFC (I2C0: SDA=8, SCL=18, IRQ=41; DIP: 1=ON, 2=OFF):");
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);
  delay(50);
  Serial.print("      I2C scan: ");
  int found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("0x%02X ", addr);
      found++;
    }
  }
  if (found == 0) Serial.print("(none)");
  Serial.println();

  pinMode(PIN_PN532_IRQ, INPUT_PULLUP);
  Serial.printf("      PN532 IRQ pin idle=%d\n", digitalRead(PIN_PN532_IRQ));
  st.pnVer = nfc.begin() ? nfc.getFirmwareVersion() : 0;
  if (st.pnVer) {
    st.pn532 = configurePn532Polling(nfc, Wire);
    Serial.printf("      Found chip PN5%02X, Firmware v%u.%u -> %s\n",
                  (unsigned)((st.pnVer >> 24) & 0xFF),
                  (unsigned)((st.pnVer >> 16) & 0xFF),
                  (unsigned)((st.pnVer >> 8) & 0xFF), st.pn532 ? "PASS" : "FAIL");
  } else {
    st.pn532 = false;
    Serial.println("      PN532 did not respond -> FAIL (check DIP 1=ON/2=OFF, SDA/SCL, VCC=3.3V)");
  }
  delay(100);

  // 6. AD Keyboard 5-key on GPIO1 (ADC1)
  Serial.println("[6/8] AD Keyboard (GPIO1 / ADC1_CH0):");
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_AD_KEYS, ADC_11db);
  st.keyIdleMv = readKeyMv();
  st.keyLastMv = st.keyIdleMv;
  Serial.printf("      Idle reading = %d mV (raw=%d) -> OK (press K1..K5 in live mode)\n",
                st.keyIdleMv, analogRead(PIN_AD_KEYS));
  delay(50);

  // 7. IR RX (GPIO39) & IR TX (GPIO40)
  Serial.println("[7/8] Infrared (IR_RX=GPIO39, IR_TX=GPIO40):");
  pinMode(PIN_IR_RX, INPUT_PULLUP);
  delay(5);
  int irIdle = digitalRead(PIN_IR_RX);
  st.irRxIdleOk = (irIdle == HIGH);
  Serial.printf("      IR_RX idle level = %d (expect 1/HIGH) -> %s\n", irIdle, st.irRxIdleOk ? "PASS" : "CHECK WIRING");
  irrecv.enableIRIn();
  irsend.begin();
  delay(50);

  // 8. Wi-Fi Gentle Passive Scan (SX1276 is asleep, PN532 is idle)
  Serial.println("[8/8] Wi-Fi Passive Scan (gentle single-shot, then OFF):");
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  int n = WiFi.scanNetworks(false, false, false, 150);
  st.wifi = (n >= 0);
  st.wifiCount = (n >= 0) ? n : 0;
  Serial.printf("      Found %d networks -> %s\n", n, st.wifi ? "PASS" : "FAIL");
  for (int i = 0; i < min(n, 5); i++) {
    Serial.printf("        %d) %s (%d dBm, ch %d)\n", i + 1, WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i));
  }
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF); // Immediately save power!

  drawDashboard();

  Serial.println("\n=== LIVE MONITOR READY ===");
  Serial.println("Commands: [s] re-run self-test | [i] send IR NEC pulse | [n] scan NFC 3s | [w] WiFi scan");
  Serial.println("Also live: press AD Keyboard buttons, point TV remote at IR RX, or tap NFC card!\n");
}

void setup() {
  // CRITICAL: Software CS pull-ups FIRST (since external 10k R1-R3 are omitted)
  pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
  pinMode(PIN_SD_CS,   OUTPUT); digitalWrite(PIN_SD_CS,   HIGH);
  pinMode(PIN_TFT_CS,  OUTPUT); digitalWrite(PIN_TFT_CS,  HIGH);

  Serial.begin(115200);
  delay(1200);

  // Initialize separate SPI buses
  spi2.begin(PIN_SPI2_SCK, PIN_SPI2_MISO, PIN_SPI2_MOSI, -1);
  spi3.begin(PIN_LORA_SCK, PIN_LORA_MISO, PIN_LORA_MOSI, -1);

  runAllTests();
}

unsigned long lastNfcPoll = 0;
int lastPrintedMv = -999;

void loop() {
  // 1. Live AD Keyboard changes
  int mv = readKeyMv();
  if (abs(mv - lastPrintedMv) > 70) {
    lastPrintedMv = mv;
    st.keyLastMv = mv;
    Serial.printf("[KEY] GPIO1 = %d mV (raw=%d)\n", mv, analogRead(PIN_AD_KEYS));
    updateLiveArea();
  }

  // 2. Live IR Receiver decode
  if (irrecv.decode(&irResults)) {
    if (irResults.value != 0 && !irResults.repeat) {
      String code = String(typeToString(irResults.decode_type)) + " 0x" + String((uint32_t)irResults.value, HEX);
      st.lastIr = code;
      Serial.printf("[IR_RX] %s (%d bits)\n", code.c_str(), irResults.bits);
      updateLiveArea();
    }
    irrecv.resume();
  }

  // 3. Gentle periodic NFC poll (short 40ms timeout every 800ms)
  if (st.pn532 && (millis() - lastNfcPoll > 800)) {
    lastNfcPoll = millis();
    Pn532Tag tag;
    if (readPn532Tag(nfc, Wire, tag, 180)) {
      String s = "";
      for (uint8_t i = 0; i < tag.length; i++) {
        if (i) s += ":";
        if (tag.uid[i] < 0x10) s += "0";
        s += String(tag.uid[i], HEX);
      }
      s.toUpperCase();
      st.lastUid = s;
      Serial.printf("[NFC] Tag UID (%d bytes): %s\n", tag.length, s.c_str());
      updateLiveArea();
      delay(400);
    }
  }

  // 4. Serial commands
  if (Serial.available()) {
    char cmd = Serial.read();
    if (cmd == 's') {
      runAllTests();
    } else if (cmd == 'i') {
      Serial.println("[IR_TX] Sending safe 38kHz NEC test code 0x00FF00FF (look via phone camera!)");
      irsend.sendNEC(0x00FF00FFUL, 32);
      irrecv.enableIRIn();
    } else if (cmd == 'n') {
      Serial.println("[NFC] Tap a card within 3 seconds...");
      Pn532Tag tag;
      const unsigned long until = millis() + 3000;
      bool found = false;
      while (st.pn532 && static_cast<int32_t>(until - millis()) > 0) {
        if (readPn532Tag(nfc, Wire, tag, 180)) { found = true; break; }
        delay(20);
      }
      if (found) {
        Serial.print("[NFC] UID: ");
        for (uint8_t i = 0; i < tag.length; i++) Serial.printf("%02X ", tag.uid[i]);
        Serial.println();
      } else {
        Serial.println("[NFC] No tag detected in 3s.");
      }
    } else if (cmd == 'w') {
      Serial.println("[WiFi] Quick passive scan...");
      WiFi.mode(WIFI_STA);
      int n = WiFi.scanNetworks(false, false, false, 150);
      Serial.printf("[WiFi] Found %d networks\n", n);
      WiFi.mode(WIFI_OFF);
    }
  }

  delay(20);
}
