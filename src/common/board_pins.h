// ADRN board definition: LilyGO T5 E-Paper S3 Pro, hardware H752-01 (V1.0 2024-12-24)
// Source: vendor schematic and docs/pinmap.md of the official repository.
#pragma once

#define ADRN_BOARD_NAME        "T5 E-Paper S3 Pro"

// Shared I2C bus (all I2C devices)
#define PIN_I2C_SDA            39
#define PIN_I2C_SCL            40
#define ADRN_I2C_PORT          0

// Shared SPI bus (LoRa + SD)
#define PIN_SPI_MISO           21
#define PIN_SPI_MOSI           13
#define PIN_SPI_SCK            14

// Touch GT911
#define PIN_TOUCH_INT          3
#define PIN_TOUCH_RST          9

// RTC PCF8563
#define PIN_RTC_INT            2

// SD card
#define PIN_SD_CS              12

// LoRa SX1262
#define PIN_LORA_CS            46
#define PIN_LORA_IRQ           10
#define PIN_LORA_RST           1
#define PIN_LORA_BUSY          47

// GPS (MIA-M10Q at 38400 or L76K at 9600), on UART pins 43/44
#define PIN_GPS_TX             43   // ESP TX -> GPS RX
#define PIN_GPS_RX             44   // ESP RX <- GPS TX

// Frontlight boost driver enable, PWM <= 1 kHz
#define PIN_FRONTLIGHT         11

// IO expander interrupt, BOOT button
#define PIN_PCA9535_INT        38
#define PIN_BOOT_BTN           0

// I2C addresses
#define ADDR_PCA9535           0x20
#define ADDR_PCF8563           0x51
#define ADDR_BQ27220           0x55
#define ADDR_GT911             0x5D
#define ADDR_TPS65185          0x68
#define ADDR_BQ25896           0x6B

// PCA9535 port 0 bits
#define PCA_P0_LORA_GPS_EN     0x01
// PCA9535 port 1 bits
#define PCA_P1_EPD_OE          0x01
#define PCA_P1_EPD_MODE        0x02
#define PCA_P1_BUTTON          0x04   // side function button, active low
#define PCA_P1_TPS_PWRUP       0x08
#define PCA_P1_VCOM_CTRL       0x10
#define PCA_P1_TPS_WAKEUP      0x20
#define PCA_P1_TPS_PWR_GOOD    0x40
#define PCA_P1_TPS_INT         0x80

// Display
#define EPD_WIDTH              960
#define EPD_HEIGHT             540
#define EPD_VCOM_MV            1560
