#include "Log.h"
#include "Radio.h"
#include <RadioLib.h>
#include <SPI.h>
#include "board_pins.h"
#include <Preferences.h>

namespace adrn {
Radio radio;
struct Sx1262 : SX1262 { using SX1262::SX1262; using SX126x::getDeviceErrors; using SX126x::clearIrqStatus; };
// The SPI bus is shared with the memory card and is started by Board. With the library's default interface a radio
// that does not answer makes it shut the whole bus down, and the card with it; this one leaves the bus alone.
// The memory card is on the same bus. The radio library locks the bus per command, so a card transfer from the main
// loop could slip in between the commands of one radio operation (transmit is about ten of them); on this board that
// leaves the radio chip answering "invalid command" at random. The bus is therefore taken once for a whole radio
// operation (see Lock below), and the library's own per-command locking is switched off.
struct SharedBusHal : ArduinoHal {
    using ArduinoHal::ArduinoHal;
    void spiBeginTransaction() override {}
    void spiEndTransaction() override {}
};
static SharedBusHal radioHal(SPI, SPISettings(2000000, MSBFIRST, SPI_MODE0));
static Sx1262 sx(new Module(&radioHal, PIN_LORA_CS, PIN_LORA_IRQ, PIN_LORA_RST, PIN_LORA_BUSY));
// Listen with the "preamble detected" and "header valid" flags recorded as well (the interrupt line still rises
// only for a finished packet): they tell the sender that a packet is arriving right now.
static const uint16_t RX_FLAGS = RADIOLIB_SX126X_IRQ_RX_DEFAULT | RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID;
// What the receiver has seen since start: LoRa preambles, headers that decoded, headers that failed, and packets
// whose checksum failed. "Signals but no packets" in the field shows up here.
static uint32_t statPreamble = 0, statHeader = 0, statHeaderErr = 0, statCrcErr = 0;
static bool headerWasSet = false;
static volatile bool needListen = false;        // the last attempt to return to receive failed: the task tries again
static void listen() {
    int st = sx.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF, RX_FLAGS, RADIOLIB_SX126X_IRQ_RX_DONE);
    needListen = st != RADIOLIB_ERR_NONE;
    if (needListen) Log.printf("[radio] could not start listening, code %d (will retry)\n", st);
}
// The radio is served by its own task on core 1. The main loop also drives the e-paper, and one refresh blocks it
// for up to a second: served from there, a packet that arrived during a refresh waited (and was overwritten by the
// next one), and every transmit froze the screen and touch for its whole time on air.
static volatile bool rxFlag = false;
static SemaphoreHandle_t evt = nullptr, mux = nullptr;
static QueueHandle_t rxQ = nullptr, txQ = nullptr;
struct TxItem { uint8_t len; uint8_t data[255]; };
static void IRAM_ATTR onDio1() { rxFlag = true; BaseType_t hp = pdFALSE; if (evt) xSemaphoreGiveFromISR(evt, &hp); if (hp) portYIELD_FROM_ISR(); }
static float tcxoV = 2.4f;
// Every use of the radio chip goes through this: the radio mutex (the task and the main loop both use the chip),
// then the SPI bus for the whole operation. Nesting is allowed; the bus is taken by the outermost one.
static int lockDepth = 0;
struct Lock {
    Lock() { if (mux) xSemaphoreTakeRecursive(mux, portMAX_DELAY); if (lockDepth++ == 0) SPI.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0)); }
    ~Lock() { if (--lockDepth == 0) SPI.endTransaction(); if (mux) xSemaphoreGiveRecursive(mux); }
};

bool Radio::begin(const LoRaParams &p) {
    if (!mux) {
        mux = xSemaphoreCreateRecursiveMutex(); evt = xSemaphoreCreateBinary();
        rxQ = xQueueCreate(8, sizeof(RxPacket)); txQ = xQueueCreate(6, sizeof(TxItem));
        xTaskCreatePinnedToCore([](void *self) { ((Radio *)self)->task(); }, "radio", 6144, this, 2, nullptr, 1);
    }
    Lock l;
    // The module's reference oscillator (TCXO) is powered from the radio chip's DIO3 pin and needs 2.4 V on this
    // board (vendor examples). The library default is 1.6 V, which leaves it under-powered and off frequency.
    int st = sx.begin(p.freqMHz, p.bwKHz, p.sf, p.cr, p.sync, p.powerDbm, p.preamble, tcxoV, false);
    ok_ = (st == RADIOLIB_ERR_NONE);
    if (!ok_) { Log.printf("[radio] begin failed %d\n", st); return false; }
    params_ = p;
    sx.setDio2AsRfSwitch(true);
    sx.setCurrentLimit(140);
    sx.setCRC(2);
    sx.setRxBoostedGainMode(true);               // a few dB more sensitivity for about 2 mA; a reader listens far more than it sends
    sx.setPacketReceivedAction(onDio1);
    return true;
}
void Radio::startReceive() { Lock l; if (ok_) { rxFlag = false; listen(); } }

// Radio task: read a packet the moment the chip reports one, and send what the main loop queued.
void Radio::task() {
    TxItem tx; bool haveTx = false; int tries = 0, attempt = 0; uint32_t nextTry = 0;
    for (;;) {
        xSemaphoreTake(evt, pdMS_TO_TICKS(haveTx ? 20 : 250));
        Lock l;
        if (!ok_) { haveTx = false; xQueueReset(txQ); continue; }
        if (needListen && !haveTx) { rxFlag = false; listen(); }   // without this a single failed command left the radio deaf until the next send
        // One look at the receiver's flags per round, used twice: for the statistics, and below to decide whether the
        // channel is busy. Reading and clearing these flags does not disturb a reception.
        bool sawPreamble = false, sawHeader = false;
        if (!rxFlag) {
            uint16_t q = sx.getIrqStatus();
            sawPreamble = q & RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED; sawHeader = q & RADIOLIB_SX126X_IRQ_HEADER_VALID;
            if (sawPreamble) { statPreamble++; sx.clearIrqStatus(RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED); }   // cleared so that noise does not read as "busy" for ever; a real packet shows its header by the next round
            if (q & RADIOLIB_SX126X_IRQ_HEADER_ERR) { statHeaderErr++; sx.clearIrqStatus(RADIOLIB_SX126X_IRQ_HEADER_ERR); }
            if (sawHeader && !headerWasSet) statHeader++;
            headerWasSet = sawHeader;
        }
        if (rxFlag) {
            rxFlag = false;
            RxPacket *rx = (RxPacket *)malloc(sizeof(RxPacket));
            size_t len = sx.getPacketLength();
            if (rx && len > 0 && len <= sizeof rx->data) {
                int st = sx.readData(rx->data, len);
                rx->len = len; rx->rssi = sx.getRSSI(); rx->snr = sx.getSNR(); rx->millis = millis();
                if (st == RADIOLIB_ERR_NONE) {
                    rxCount_++;
                    Log.printf("[radio] packet %u bytes, RSSI %.0f dBm, SNR %.1f dB, frequency error %.0f Hz\n", (unsigned)len, rx->rssi, rx->snr, sx.getFrequencyError());
                    if (xQueueSend(rxQ, rx, 0) != pdTRUE) Log.println("[radio] receive queue full, packet dropped");
                } else { statCrcErr++; Log.printf("[radio] packet dropped, code %d\n", st); }
            }
            free(rx);
            listen();
        }
        if (!haveTx && xQueueReceive(txQ, &tx, 0) == pdTRUE) { haveTx = true; tries = 0; attempt = 0; nextTry = millis(); }
        if (haveTx && !rxFlag && (int32_t)(millis() - nextTry) >= 0) {
            // Listen before talking, without leaving receive mode. (A channel scan here put the chip in standby and
            // threw away the very packet that made the channel busy.) A preamble or a header seen this round means
            // someone is on the air: wait a random moment and look again, up to 12 times (about 3 s).
            if ((sawHeader || sawPreamble) && tries < 12) { tries++; nextTry = millis() + 100 + esp_random() % 200; }
            else {
                uint32_t t0 = millis(); int st = sx.transmit(tx.data, tx.len);
                rxFlag = false;                  // the transmit-done interrupt uses the same line as receive: it is not a packet
                listen();
                if (st == RADIOLIB_ERR_NONE) { txCount_++; haveTx = false; Log.printf("[radio] sent %u bytes in %lu ms%s\n", tx.len, (unsigned long)(millis() - t0), tries ? " (after waiting for the channel)" : ""); }
                else if (attempt < 1) { attempt++; nextTry = millis() + 60; Log.printf("[radio] transmit failed, code %d, trying once more\n", st); }
                else { haveTx = false; Log.printf("[radio] transmit failed, code %d, packet given up\n", st); }
            }
        }
    }
}
bool Radio::poll(RxPacket &out) { return rxQ && xQueueReceive(rxQ, &out, 0) == pdTRUE; }
int Radio::send(const uint8_t *data, size_t len) {
    if (!ok_ || !txQ || len == 0 || len > 255) return -1;
    TxItem *t = (TxItem *)malloc(sizeof(TxItem)); if (!t) return -1;
    t->len = len; memcpy(t->data, data, len);
    bool queued = xQueueSend(txQ, t, 0) == pdTRUE; free(t);
    if (!queued) { Log.println("[radio] transmit queue full"); return -1; }
    xSemaphoreGive(evt);
    return 0;
}
uint8_t loraPresetIndex() { Preferences pr; uint8_t i = LORA_PRESET_DEFAULT; if (pr.begin("adrn", true)) { i = pr.getUChar("lora_preset", LORA_PRESET_DEFAULT); pr.end(); } return i < LORA_PRESET_COUNT ? i : LORA_PRESET_DEFAULT; }
void loraPresetSave(uint8_t i) { Preferences pr; if (pr.begin("adrn", false)) { pr.putUChar("lora_preset", i); pr.end(); } }
void Radio::sleep() { Lock l; if (ok_) sx.sleep(true); ok_ = false; }   // before deep sleep: the task leaves the chip alone from here
// Self-test without a second radio: chip errors, the noise floor while listening, and what has been heard.
void Radio::selfTest(float tcxo) {
    Lock l;
    if (tcxo > 0) { tcxoV = tcxo; bool on = begin(params_); if (on) startReceive(); Log.printf("[radio] restarted with TCXO %.1f V: %s\n", tcxo, on ? "ok" : "FAILED"); }
    if (!ok_) { Log.println("[radio] off or not found"); return; }
    uint16_t err = sx.getDeviceErrors();
    Log.printf("[radio] chip errors 0x%03x%s\n", err, (err & 0x20) ? " (oscillator failed to start)" : err ? "" : " (none)");
    listen(); delay(30);
    float lo = 0, hi = -200, sum = 0; const int N = 40;
    for (int i = 0; i < N; i++) { float v = sx.getRSSI(false); sum += v; if (v < lo) lo = v; if (v > hi) hi = v; delay(15); }
    Log.printf("[radio] %.3f MHz BW %.1f SF%u TCXO %.1f V: noise floor %.0f dBm (min %.0f, max %.0f)\n", params_.freqMHz, params_.bwKHz, params_.sf, tcxoV, sum / N, lo, hi);
    Log.printf("[radio] heard since start: %u preambles, %u headers decoded, %u header errors, %u packets with bad checksum, %u good packets\n", (unsigned)statPreamble, (unsigned)statHeader, (unsigned)statHeaderErr, (unsigned)statCrcErr, (unsigned)rxCount_);
}
void Radio::end() { Lock l; if (ok_) sx.sleep(false); ok_ = false; }
}
