// ADRN hardware probe for the T5 E-Paper S3 Pro.
// Exercises every peripheral and prints a report on serial and on the panel.
#define XPOWERS_CHIP_BQ25896

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <SD.h>
#include <WiFi.h>
#include <RadioLib.h>
#include <XPowersLib.h>
#include <SensorPCF8563.hpp>
#include <TouchDrvGT911.hpp>
#include <bq27220.h>
#include "epdiy.h"
#include "epd_highlevel.h"
#include "board/pca9555.h"
extern "C" {
#include "board/tps65185.h"
}
#include "board_pins.h"
#include "firasans_12.h"
#include "firasans_20.h"

static EpdiyHighlevelState hl;
static XPowersPPM ppm;
static BQ27220 gauge;
static SensorPCF8563 rtc;
static TouchDrvGT911 touch;
static SX1262 radio = new Module(PIN_LORA_CS, PIN_LORA_IRQ, PIN_LORA_RST, PIN_LORA_BUSY);
#define SerialGPS Serial2

struct Result { const char *name; bool ok; char detail[64]; };
static Result results[16];
static int nresults = 0;
static void record(const char *name, bool ok, const char *fmt, ...) {
    Result &r = results[nresults++];
    r.name = name; r.ok = ok;
    va_list ap; va_start(ap, fmt); vsnprintf(r.detail, sizeof r.detail, fmt, ap); va_end(ap);
    Serial.printf("[%s] %-14s %s\n", ok ? "OK " : "FAIL", name, r.detail);
}

static const char *i2cName(uint8_t a) {
    switch (a) {
        case ADDR_PCA9535: return "PCA9535 IO expander";
        case ADDR_PCF8563: return "PCF8563 RTC";
        case ADDR_BQ27220: return "BQ27220 fuel gauge";
        case ADDR_GT911:   return "GT911 touch";
        case 0x14:         return "GT911 touch (alt)";
        case ADDR_TPS65185:return "TPS65185 EPD power";
        case ADDR_BQ25896: return "BQ25896 charger";
        default:           return "unknown";
    }
}

static int cursorY = 90;
static void panelLine(const char *txt, const EpdFont *font = &FiraSans_12) {
    int x = 20, y = cursorY;
    EpdFontProperties props = epd_font_properties_default();
    epd_write_string(font, txt, &x, &y, epd_hl_get_framebuffer(&hl), &props);
    cursorY += (font == &FiraSans_20) ? 34 : 24;
}
static void panelFlush() {
    epd_poweron();
    static bool once = false;
    if (!once) { once = true; int8_t t = tps_read_thermistor(ADRN_I2C_PORT); Serial.printf("  TPS65185 thermistor: %d C (driver reports fixed %.0f)\n", t, epd_ambient_temperature()); }
    epd_hl_update_screen(&hl, MODE_GL16, (int)epd_ambient_temperature());
    epd_poweroff();
}

static int gpsListen(uint32_t baud, uint32_t ms, char *sample, size_t n) {
    SerialGPS.updateBaudRate(baud);
    while (SerialGPS.available()) SerialGPS.read();
    uint32_t t0 = millis(); int sentences = 0; String line;
    sample[0] = 0;
    while (millis() - t0 < ms) {
        while (SerialGPS.available()) {
            char c = SerialGPS.read();
            if (c == '$') { line = "$"; }
            else if (c == '\n') { if (line.startsWith("$G") && line.length() > 6) { sentences++; if (!sample[0]) strlcpy(sample, line.c_str(), n); } line = ""; }
            else if (line.length() && line.length() < 120) line += c;
        }
        delay(2);
    }
    return sentences;
}

void setup() {
    pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
    pinMode(PIN_SD_CS, OUTPUT);   digitalWrite(PIN_SD_CS, HIGH);
    pinMode(PIN_PCA9535_INT, INPUT_PULLUP);
    pinMode(PIN_BOOT_BTN, INPUT_PULLUP);

    Serial.begin(115200);
    uint32_t w = millis(); while (!Serial && millis() - w < 4000) delay(10);
    delay(300);
    Serial.println("\n==== ADRN hardware probe ====");
    Serial.printf("Chip: %s rev %d, %d cores @ %d MHz\n", ESP.getChipModel(), ESP.getChipRevision(), ESP.getChipCores(), ESP.getCpuFreqMHz());
    Serial.printf("Flash: %u MB, PSRAM: %u MB, heap free: %u\n", ESP.getFlashChipSize() >> 20, ESP.getPsramSize() >> 20, ESP.getFreeHeap());
    record("MCU", ESP.getPsramSize() > 0, "ESP32-S3 %uMB flash %uMB PSRAM", ESP.getFlashChipSize() >> 20, ESP.getPsramSize() >> 20);

    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI);
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);

    // Fuel gauge first, before epdiy installs its own I2C driver (vendor order).
    Serial.println("\n-- BQ27220 gauge --");
    bool gOk = false;
    for (int i = 0; i < 3 && !gOk; i++) { gOk = gauge.init(); if (!gOk) delay(100); }
    if (gOk) Serial.printf("  V=%u mV I=%d mA SOC=%u%% SOH=%u%% remain=%u mAh full=%u mAh design=%u mAh T=%.1f C\n",
        gauge.getVoltage(), gauge.getCurrent(), gauge.getStateOfCharge(), gauge.getStateOfHealth(),
        gauge.getRemainingCapacity(), gauge.getFullChargeCapacity(), gauge.getDesignCapacity(), gauge.getTemperature() / 10.0 - 273.15);
    record("Fuel gauge", gOk, gOk ? "%umV %d%% %dmA" : "no answer after 3 tries", gauge.getVoltage(), gauge.getStateOfCharge(), gauge.getCurrent());

    // 1. I2C scan
    Serial.println("\n-- I2C scan --");
    int found = 0; char list[64] = "";
    for (uint8_t a = 0x08; a < 0x78; a++) {
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
            Serial.printf("  0x%02X  %s\n", a, i2cName(a));
            found++; char t[8]; snprintf(t, sizeof t, "%02X ", a); strlcat(list, t, sizeof list);
        }
    }
    record("I2C bus", found >= 5, "%d devices: %s", found, list);

    // 2. Display (epdiy v7 board: TPS65185 + PCA9535)
    Serial.println("\n-- Display --");
    epd_init(&epd_board_v7, &ED047TC1, EPD_LUT_64K);
    epd_set_vcom(EPD_VCOM_MV);
    hl = epd_hl_init(EPD_BUILTIN_WAVEFORM);
    epd_set_rotation(EPD_ROT_INVERTED_PORTRAIT);
    epd_set_lcd_pixel_clock_MHz(17);
    Wire.end(); Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 100000);   // epdiy re-ran i2c_param_config on port 0; re-init Wire so the gauge answers again
    uint32_t t0 = millis();
    epd_poweron(); epd_clear(); epd_poweroff();
    uint32_t clearMs = millis() - t0;
    float temp = epd_ambient_temperature();
    Serial.printf("  %dx%d rotated, clear took %u ms, panel temp %.1f C\n", epd_rotated_display_width(), epd_rotated_display_height(), clearMs, temp);
    record("Display", temp > -20 && temp < 80, "%dx%d, clear %ums, %.1fC", epd_rotated_display_width(), epd_rotated_display_height(), clearMs, temp);

    // grey ramp test pattern at the bottom
    uint8_t *fb = epd_hl_get_framebuffer(&hl);
    int W = epd_rotated_display_width(), H = epd_rotated_display_height();
    for (int i = 0; i < 16; i++) {
        EpdRect r = { .x = i * (W / 16), .y = H - 70, .width = W / 16, .height = 50 };
        epd_fill_rect(r, (uint8_t)(i * 17), fb);
    }
    EpdRect border = { .x = 2, .y = 2, .width = W - 4, .height = H - 4 };
    epd_draw_rect(border, 0, fb);
    panelLine("ADRN hardware probe", &FiraSans_20);
    panelFlush();

    // 3. IO expander
    Serial.println("\n-- PCA9535 --");
    uint8_t in0 = pca9555_read_input(ADRN_I2C_PORT, 0), in1 = pca9555_read_input(ADRN_I2C_PORT, 1);
    uint8_t cfg0 = pca9555_read_config(ADRN_I2C_PORT, 0), cfg1 = pca9555_read_config(ADRN_I2C_PORT, 1);
    Serial.printf("  in0=0x%02X in1=0x%02X cfg0=0x%02X cfg1=0x%02X\n", in0, in1, cfg0, cfg1);
    Serial.printf("  LoRa/GPS rail: %s, TPS power good: %s, side button: %s\n",
        (in0 & PCA_P0_LORA_GPS_EN) ? "ON" : "off", (in1 & PCA_P1_TPS_PWR_GOOD) ? "yes" : "no", (in1 & PCA_P1_BUTTON) ? "released" : "PRESSED");
    record("IO expander", (in0 & PCA_P0_LORA_GPS_EN), "rail %s, button %s", (in0 & PCA_P0_LORA_GPS_EN) ? "on" : "OFF", (in1 & PCA_P1_BUTTON) ? "up" : "down");

    // 4. Charger
    Serial.println("\n-- BQ25896 charger --");
    bool ppmOk = ppm.init(Wire, PIN_I2C_SDA, PIN_I2C_SCL, ADDR_BQ25896);
    if (ppmOk) {
        ppm.setSysPowerDownVoltage(3300);
        ppm.setInputCurrentLimit(3250);
        ppm.disableCurrentLimitPin();
        ppm.setChargeTargetVoltage(4208);
        ppm.setPrechargeCurr(64);
        ppm.setChargerConstantCurr(1024);
        ppm.enableMeasure();
        ppm.enableCharge();
        delay(600);
        Serial.printf("  VBUS %u mV (%s), VBAT %u mV, VSYS %u mV, charge: %s, power good: %d\n",
            ppm.getVbusVoltage(), ppm.getBusStatusString(), ppm.getBattVoltage(), ppm.getSystemVoltage(), ppm.getChargeStatusString(), ppm.isPowerGood());
    }
    record("Charger", ppmOk, ppmOk ? "VBUS %umV VBAT %umV %s" : "not found", ppm.getVbusVoltage(), ppm.getBattVoltage(), ppm.getChargeStatusString());

    // 6. RTC
    Serial.println("\n-- PCF8563 RTC --");
    bool rtcOk = rtc.begin(Wire, ADDR_PCF8563, PIN_I2C_SDA, PIN_I2C_SCL);
    RTC_DateTime dt;
    if (rtcOk) { dt = rtc.getDateTime(); Serial.printf("  %04d-%02d-%02d %02d:%02d:%02d\n", dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second); }
    record("RTC", rtcOk, rtcOk ? "%04d-%02d-%02d %02d:%02d:%02d" : "not found", dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second);

    // 7. Touch
    Serial.println("\n-- GT911 touch --");
    touch.setPins(PIN_TOUCH_RST, PIN_TOUCH_INT);
    bool tOk = touch.begin(Wire, GT911_SLAVE_ADDRESS_L, PIN_I2C_SDA, PIN_I2C_SCL);
    int16_t rx = 0, ry = 0;
    if (tOk) { touch.setInterruptMode(LOW_LEVEL_QUERY); touch.getResolution(&rx, &ry); Serial.printf("  resolution %dx%d, max points %d\n", rx, ry, touch.getMaxTouchPoint()); }
    record("Touch", tOk, tOk ? "GT911 %dx%d %dpt" : "not found", rx, ry, touch.getMaxTouchPoint());

    // 8. SD card
    Serial.println("\n-- SD card --");
    bool sdOk = SD.begin(PIN_SD_CS, SPI, 20000000);
    uint64_t sdMB = 0; int files = 0;
    if (sdOk && SD.cardType() != CARD_NONE) {
        sdMB = SD.cardSize() >> 20;
        File root = SD.open("/");
        for (File f = root.openNextFile(); f && files < 50; f = root.openNextFile()) { files++; if (files <= 10) Serial.printf("  %s %s %u\n", f.isDirectory() ? "d" : "f", f.name(), (unsigned)f.size()); }
        Serial.printf("  %llu MB, %d entries in root\n", sdMB, files);
    } else sdOk = false;
    record("SD card", sdOk, sdOk ? "%llu MB, %d root entries" : "no card", sdMB, files);

    // 9. LoRa
    Serial.println("\n-- SX1262 LoRa --");
    int st = radio.begin(869.525, 250.0, 11, 5, 0x2B, 22, 16);  // Meshtastic EU_868 LongFast
    bool lOk = (st == RADIOLIB_ERR_NONE);
    float rssi = 0;
    if (lOk) { radio.setDio2AsRfSwitch(true); radio.startReceive(); delay(200); rssi = radio.getRSSI(false); radio.standby(); Serial.printf("  init ok, channel noise %.1f dBm\n", rssi); }
    else Serial.printf("  begin failed, code %d\n", st);
    record("LoRa", lOk, lOk ? "SX1262 ok, noise %.0f dBm" : "code %d", lOk ? rssi : (float)st);

    // 10. GPS
    Serial.println("\n-- GPS --");
    SerialGPS.begin(9600, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    SerialGPS.setTimeout(10);
    char sample[128];
    int n96 = gpsListen(9600, 2500, sample, sizeof sample);
    char sample38[128];
    int n38 = gpsListen(38400, 2500, sample38, sizeof sample38);
    Serial.printf("  NMEA sentences: %d @9600, %d @38400\n", n96, n38);
    if (n96) Serial.printf("  %s\n", sample);
    if (n38) Serial.printf("  %s\n", sample38);
    bool gpsOk = n96 || n38;
    record("GPS", gpsOk, gpsOk ? "%s @%d baud" : "silent on both bauds (rail %s)", n38 ? "u-blox M10Q" : "L76K", n38 ? 38400 : 9600, (in0 & 1) ? "on" : "off");

    // 11. Frontlight
    Serial.println("\n-- Frontlight --");
    ledcSetup(7, 1000, 8); ledcAttachPin(PIN_FRONTLIGHT, 7);
    for (int d = 0; d <= 128; d += 8) { ledcWrite(7, d); delay(25); }
    delay(400);
    for (int d = 128; d >= 0; d -= 8) { ledcWrite(7, d); delay(25); }
    ledcWrite(7, 0);
    record("Frontlight", true, "PWM ramp done on GPIO%d (watch panel)", PIN_FRONTLIGHT);

    // 12. Wi-Fi scan
    Serial.println("\n-- Wi-Fi scan --");
    WiFi.mode(WIFI_STA);
    int n = WiFi.scanNetworks(false, true);
    for (int i = 0; i < n && i < 8; i++) Serial.printf("  %-28s ch%2d %4d dBm %s\n", WiFi.SSID(i).c_str(), WiFi.channel(i), WiFi.RSSI(i), WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "open" : "");
    record("Wi-Fi", n > 0, "%d networks, best %d dBm", n, n ? WiFi.RSSI(0) : 0);
    WiFi.mode(WIFI_OFF);

    // Report on panel
    for (int i = 0; i < nresults; i++) {
        char line[120];
        snprintf(line, sizeof line, "%s  %s: %s", results[i].ok ? "OK" : "--", results[i].name, results[i].detail);
        panelLine(line);
    }
    panelLine("Touch the screen, press the side button or BOOT.", &FiraSans_12);
    panelFlush();
    Serial.println("\n==== probe done; interactive phase: touch, side button, BOOT ====");
}

void loop() {
    static uint32_t lastStatus = 0;
    static bool lastBoot = true, lastSide = true;
    static int16_t x[2], y[2];

    if (touch.isPressed()) {
        uint8_t pts = touch.getPoint(x, y, 2);
        if (pts) {
            Serial.printf("touch %d pt: (%d,%d)%s\n", pts, x[0], y[0], pts > 1 ? " +2nd" : "");
            uint8_t *fb = epd_hl_get_framebuffer(&hl);
            epd_fill_circle(x[0], y[0], 6, 0, fb);
            EpdRect area = { .x = x[0] - 10, .y = y[0] - 10, .width = 20, .height = 20 };
            epd_poweron();
            epd_hl_update_area(&hl, MODE_DU, (int)epd_ambient_temperature(), area);
            epd_poweroff();
        }
    }
    bool boot = digitalRead(PIN_BOOT_BTN);
    if (boot != lastBoot) { Serial.printf("BOOT button %s\n", boot ? "released" : "PRESSED"); lastBoot = boot; }
    bool side = pca9555_read_input(ADRN_I2C_PORT, 1) & PCA_P1_BUTTON;
    if (side != lastSide) { Serial.printf("Side button %s\n", side ? "released" : "PRESSED"); lastSide = side; }

    if (millis() - lastStatus > 10000) {
        lastStatus = millis();
        Serial.printf("[status] VBAT %u mV, SOC %u%%, I %d mA, charger: %s, panel %.1f C, heap %u\n",
            gauge.getVoltage(), gauge.getStateOfCharge(), gauge.getCurrent(), ppm.getChargeStatusString(), epd_ambient_temperature(), ESP.getFreeHeap());
    }
    delay(20);
}
