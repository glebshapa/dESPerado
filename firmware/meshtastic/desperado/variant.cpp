// SPDX-License-Identifier: GPL-3.0-only
#include "configuration.h"
#include "input/InputBroker.h"
#include "slot_identity.h"

static const char slotIdentity[] __attribute__((section(".rodata_custom_desc"))) = "dESPerado/Mesh/1";

namespace {
input_broker_event readKey() {
    int mv = analogReadMilliVolts(1);
    if (mv < 230) return INPUT_BROKER_LEFT;
    if (mv < 750) return INPUT_BROKER_UP;
    if (mv < 1330) return INPUT_BROKER_DOWN;
    if (mv < 1995) return INPUT_BROKER_RIGHT;
    if (mv < 2780) return INPUT_BROKER_SELECT;
    return INPUT_BROKER_NONE;
}

class PanelKeys : public concurrency::OSThread {
    input_broker_event previous = INPUT_BROKER_NONE;
    input_broker_event stable = INPUT_BROKER_NONE;
    uint32_t changedAt = 0;
    uint32_t pressedAt = 0;
public:
    PanelKeys() : OSThread("PanelKeys", 25) {}
    int32_t runOnce() override {
        const auto key = readKey();
        const uint32_t now = millis();
        if (key != previous) {
            previous = key;
            changedAt = now;
        }
        if (now - changedAt >= 40 && stable != key) {
            if (key == INPUT_BROKER_NONE && inputBroker) {
                InputEvent event{};
                event.source = "panel";
                event.inputEvent = stable;
                inputBroker->injectInputEvent(&event);
            }
            stable = key;
            pressedAt = now;
        }
        if (stable == INPUT_BROKER_LEFT && now - pressedAt >= 2000) {
            const auto os = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr);
            if (slotHasIdentity(os, OS_ID) && esp_ota_set_boot_partition(os) == ESP_OK)
                ESP.restart();
            pressedAt = now;
        }
        return 25;
    }
};
}

void earlyInitVariant() {
    pinMode(9, OUTPUT);
    digitalWrite(9, HIGH); // microSD shares the display wires
}

void lateInitVariant() {
    analogSetPinAttenuation(1, ADC_11db);
    static PanelKeys keys;
    Serial.println(slotIdentity);
}
