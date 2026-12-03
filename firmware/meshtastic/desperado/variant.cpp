// SPDX-License-Identifier: GPL-3.0-only
#include "configuration.h"
#include "BluetoothStatus.h"
#include "main.h"
#include "panel_geometry.h"
#include "slot_identity.h"
#include "concurrency/OSThread.h"
#include <Adafruit_ST7789.h>
#include <U8g2_for_Adafruit_GFX.h>
#include <atomic>

static const char slotIdentity[] __attribute__((section(".rodata_custom_desc"))) = "dESPerado/Mesh/2";

namespace {
constexpr int cardSelect = 9, panelAdc = 1, returnButtonMv = 230;
constexpr int backlight = 47;

esp_err_t selectDesperado() {
    const auto os = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
    if (!slotHasIdentity(os, OS_ID)) return ESP_ERR_NOT_FOUND;
    if (esp_ota_get_boot_partition() == os) return ESP_OK;
    return esp_ota_set_boot_partition(os);
}

class PairingPanel : public concurrency::OSThread, public Observer<const meshtastic::Status *> {
    SPIClass panelSpi{HSPI};
    Adafruit_ST7789 panel{&panelSpi, 10, 14, 21};
    GFXcanvas1 frame{SCREEN_W, SCREEN_H};
    U8G2_FOR_ADAFRUIT_GFX text;
    std::atomic<int32_t> bluetooth{waiting};
    int32_t shown = INT32_MIN;
    bool returnFailed = false;
    bool leftHeld = false;
    uint32_t heldSince = 0;
    const String deviceName{getDeviceName()};

    static constexpr int32_t unavailable = -3, waiting = -2, connected = -1;

public:
    PairingPanel() : OSThread("PairingPanel", 25) {
        const auto &geometry = panelGeometry();
        panelSpi.begin(12, 13, 11, -1);
        // Keep the address window and rotation identical to the dESPerado OS driver.
        panel.init(240, 280);
        panel.setSPISpeed(24000000);
        panel.setRotation(geometry.rotation);
        panel.fillScreen(ST77XX_BLACK);
        ledcSetup(0, 5000, 8);
        ledcAttachPin(backlight, 0);
        ledcWrite(0, geometry.brightness * 255 / 100);
        text.begin(frame);
        text.setFontMode(1);
        text.setForegroundColor(1);
        observe(&bluetoothStatus->onNewStatus);
    }

private:
    int onNotify(const meshtastic::Status *status) override {
        const auto &bleStatus = *static_cast<const meshtastic::BluetoothStatus *>(status);
        using State = meshtastic::BluetoothStatus::ConnectionState;
        switch (bleStatus.getConnectionState()) {
        case State::PAIRING: bluetooth.store(std::atoi(bleStatus.getPasskey().c_str())); break;
        case State::CONNECTED: bluetooth.store(connected); break;
        case State::DISCONNECTED: bluetooth.store(waiting); break;
        }
        return 0;
    }

    void center(int baseline, const char *label, const uint8_t *font = u8g2_font_10x20_t_cyrillic) {
        text.setFont(font);
        const int x = (SCREEN_W - text.getUTF8Width(label)) / 2;
        text.drawUTF8(x, baseline, label);
        text.drawUTF8(x + 1, baseline, label);
    }

    void draw(int32_t state) {
        if (!frame.getBuffer()) return;
        frame.fillScreen(0);
        center(50, "Meshtastic", u8g2_font_inr24_t_cyrillic);
        if (state >= 0) {
            char pin[8];
            snprintf(pin, sizeof(pin), "%03u %03u", unsigned(state) / 1000, unsigned(state) % 1000);
            center(88, "Код Bluetooth");
            center(143, pin, u8g2_font_inr42_t_cyrillic);
            center(180, "Введи код на телефоне");
        } else {
            center(99, state == connected ? "Подключено" : state == unavailable ? "Bluetooth выключен" : "Подключись в приложении");
            center(141, deviceName.c_str());
            center(174, "Настройки в Meshtastic");
        }
        if (returnFailed) center(217, "Ошибка загрузки ОС");
        else {
            frame.fillTriangle(29, 211, 40, 205, 40, 217, 1);
            center(217, "  Держи 2 с для выхода");
        }

        const ScreenProjection projection(panelGeometry().corners);
        uint16_t row[SCREEN_W];
        panel.startWrite();
        panel.setAddrWindow(0, 0, SCREEN_W, SCREEN_H);
        for (int y = 0; y < SCREEN_H; ++y) {
            for (int x = 0; x < SCREEN_W; ++x) {
                const int src = projection.sourceIndex(x, y);
                row[x] = src >= 0 && frame.getPixel(src % SCREEN_W, src / SCREEN_W) ? ST77XX_WHITE : ST77XX_BLACK;
            }
            panel.writePixels(row, SCREEN_W);
        }
        panel.endWrite();
    }

    int32_t runOnce() override {
        const uint32_t now = millis();
        if (analogReadMilliVolts(panelAdc) >= returnButtonMv) leftHeld = false;
        else if (!leftHeld) {
            leftHeld = true;
            heldSince = now;
        } else if (now - heldSince >= 2000) {
            if (selectDesperado() == ESP_OK) ESP.restart();
            returnFailed = true;
            shown = INT32_MIN;
            heldSince = now;
        }

        const int32_t state = config.bluetooth.enabled
#if HAS_WIFI
                              && !config.network.wifi_enabled
#endif
                              ? bluetooth.load() : unavailable;
        if (state != shown) {
            shown = state;
            draw(state);
        }
        return 25;
    }
};
}

void earlyInitVariant() {
    pinMode(cardSelect, OUTPUT);
    digitalWrite(cardSelect, HIGH); // microSD shares the display wires.
    // The menu switches slots once. Restore the primary boot slot before starting the node.
    const esp_err_t result = selectDesperado();
    Serial.begin(115200);
    Serial.printf("[Mesh] Default boot slot: %s\n", esp_err_to_name(result));
    if (result == ESP_OK && esp_reset_reason() != ESP_RST_SW) ESP.restart();
}

void lateInitVariant() {
    analogSetPinAttenuation(panelAdc, ADC_11db);
    static PairingPanel pairing;
    Serial.println(slotIdentity);
    Serial.printf("[Mesh] Pairing panel: rotation=%d, calibration=%s\n", panelGeometry().rotation,
                  panelGeometry().corners.isDefault() ? "default" : "saved");
}
