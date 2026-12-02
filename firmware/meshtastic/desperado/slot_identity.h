#pragma once
#include <esp_ota_ops.h>
#include <esp_image_format.h>
#include <cstring>

// The ESP-IDF linker script places .rodata_custom_desc immediately after esp_app_desc_t.
constexpr size_t SLOT_ID_OFFSET = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
constexpr char OS_ID[] = "dESPerado/OS/1";
constexpr char MESH_ID[] = "dESPerado/Mesh/1";

template <size_t N>
bool slotHasIdentity(const esp_partition_t* slot, const char (&expected)[N]) {
    char actual[N];
    return slot && esp_partition_read(slot, SLOT_ID_OFFSET, actual, N) == ESP_OK &&
           std::memcmp(actual, expected, N) == 0;
}
