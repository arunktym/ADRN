#include "Log.h"
#include "Radio.h"
#include <RadioLib.h>
#include "board_pins.h"
#include <Preferences.h>

namespace adrn {
Radio radio;
static SX1262 sx = new Module(PIN_LORA_CS, PIN_LORA_IRQ, PIN_LORA_RST, PIN_LORA_BUSY);
static volatile bool rxFlag = false;
static void IRAM_ATTR onRx() { rxFlag = true; }

bool Radio::begin(const LoRaParams &p) {
    int st = sx.begin(p.freqMHz, p.bwKHz, p.sf, p.cr, p.sync, p.powerDbm, p.preamble);
    ok_ = (st == RADIOLIB_ERR_NONE);
    if (!ok_) { Log.printf("[radio] begin failed %d\n", st); return false; }
    params_ = p;
    sx.setDio2AsRfSwitch(true);
    sx.setCurrentLimit(140);
    sx.setCRC(2);
    sx.setPacketReceivedAction(onRx);
    return true;
}
bool Radio::configure(const LoRaParams &p) {
    if (!ok_) return false;
    sx.standby();
    bool r = sx.setFrequency(p.freqMHz) == 0 && sx.setBandwidth(p.bwKHz) == 0 && sx.setSpreadingFactor(p.sf) == 0 &&
             sx.setCodingRate(p.cr) == 0 && sx.setSyncWord(p.sync) == 0 && sx.setOutputPower(p.powerDbm) == 0 && sx.setPreambleLength(p.preamble) == 0;
    if (r) params_ = p;
    return r;
}
void Radio::startReceive() { if (ok_) { rxFlag = false; sx.startReceive(); } }
bool Radio::poll(RxPacket &out) {
    if (!ok_ || !rxFlag) return false;
    rxFlag = false;
    size_t len = sx.getPacketLength();
    if (len == 0 || len > sizeof out.data) { sx.startReceive(); return false; }
    int st = sx.readData(out.data, len);
    out.len = len; out.rssi = sx.getRSSI(); out.snr = sx.getSNR(); out.millis = millis();
    sx.startReceive();
    if (st == RADIOLIB_ERR_NONE) { rxCount_++; return true; }
    return false;
}
int Radio::send(const uint8_t *data, size_t len) {
    if (!ok_) return -1;
    int st = sx.transmit(const_cast<uint8_t *>(data), len);
    if (st == RADIOLIB_ERR_NONE) txCount_++;
    sx.startReceive();
    return st;
}
uint32_t Radio::airtimeMs(size_t len) { return ok_ ? sx.getTimeOnAir(len) / 1000 : 0; }
bool Radio::channelBusy() {
    if (!ok_) return false;
    int st = sx.scanChannel(); bool busy = st == RADIOLIB_LORA_DETECTED;
    rxFlag = false; sx.startReceive();
    return busy;
}
uint8_t loraPresetIndex() { Preferences pr; uint8_t i = LORA_PRESET_DEFAULT; if (pr.begin("adrn", true)) { i = pr.getUChar("lora_preset", LORA_PRESET_DEFAULT); pr.end(); } return i < LORA_PRESET_COUNT ? i : LORA_PRESET_DEFAULT; }
void loraPresetSave(uint8_t i) { Preferences pr; if (pr.begin("adrn", false)) { pr.putUChar("lora_preset", i); pr.end(); } }
float Radio::noiseFloor() { return ok_ ? sx.getRSSI(false) : 0; }
void Radio::sleep() { if (ok_) sx.sleep(true); }
void Radio::wake() { if (ok_) { sx.standby(); sx.startReceive(); } }
}
