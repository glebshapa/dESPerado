#pragma once
#define DESPERADO_PANEL
#define HAS_GPS 0
#define I2C_SDA 8
#define I2C_SCL 18
#define USE_RF95
#define LORA_SCK 4
#define LORA_MISO 5
#define LORA_MOSI 6
#define LORA_CS 7
#define LORA_RESET 15
#define LORA_DIO0 16
#define LORA_DIO1 17
#define BUTTON_PIN 0
#define BUTTON_NEED_PULLUP

// Arduino SPI (FSPI) owns SPI2 for LoRa. LovyanGFX uses the other host.
#define USE_TFTDISPLAY 1
#define ST7789_SPI_HOST SPI3_HOST
#define ST7789_CS 10
#define ST7789_RS 14
#define ST7789_SDA 11
#define ST7789_SCK 12
#define ST7789_RESET 21
#define ST7789_MISO -1
#define ST7789_BUSY -1
#define ST7789_BL 47
#define TFT_BL 47
#define TFT_HEIGHT 280
#define TFT_WIDTH 240
#define TFT_OFFSET_X 0
#define TFT_OFFSET_Y 20
#define TFT_OFFSET_ROTATION 0
#define SCREEN_ROTATE
#define SPI_FREQUENCY 40000000
#define SPI_READ_FREQUENCY 16000000
#define SCREEN_TRANSITION_FRAMERATE 4
