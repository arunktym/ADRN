// SX1262 LoRa driver and the MeshCore radio presets.
#pragma once
#include <Arduino.h>
#include <functional>

namespace adrn {
struct LoRaParams {
    float freqMHz; float bwKHz; uint8_t sf; uint8_t cr; uint8_t sync; int8_t powerDbm; uint16_t preamble;
};

// Named presets. Index is stored in NVS "lora_preset". MeshCore presets follow the community list
// (api.meshcore.nz); pathHash is MeshCore's path hash size for the preset (1..3 bytes).
struct LoRaPreset { const char *name; uint8_t proto; LoRaParams p; uint8_t pathHash; };   // proto reserved (0)
static const LoRaPreset LORA_PRESETS[] = {
    // Checked against nswmesh.au/meshcore/frequency and meshsydney.com/wiki (2026): Wide runs SF11 (the MeshCore
    // app's "Australia" preset says SF10, which matches no network), Narrow uses coding rate 4/8.
    { "Australia Wide (915.8)",     0, { 915.800f, 250.0f, 11, 5, 0x12, 22, 16 }, 2 },
    { "Sydney, NSW (Mid 915.075)",  0, { 915.075f, 125.0f,  9, 5, 0x12, 22, 16 }, 2 },
    { "Victoria (Narrow 916.575)",  0, { 916.575f,  62.5f,  7, 8, 0x12, 22, 32 }, 2 },
    { "MeshCore Australia QLD",                0, { 923.125f,  62.5f,  8, 5, 0x12, 22, 32 }, 2 },
    { "MeshCore Australia SA/WA",              0, { 923.125f,  62.5f,  8, 8, 0x12, 22, 32 }, 2 },
    { "MeshCore New Zealand Narrow",           0, { 917.375f,  62.5f,  7, 5, 0x12, 22, 32 }, 2 },
    { "MeshCore USA (910.525, SF7)",           0, { 910.525f,  62.5f,  7, 5, 0x12, 22, 32 }, 1 },
    { "MeshCore EU/UK Narrow (869.618)",       0, { 869.618f,  62.5f,  8, 8, 0x12, 22, 32 }, 1 },
};
static const uint8_t LORA_PRESET_COUNT = sizeof(LORA_PRESETS) / sizeof(LORA_PRESETS[0]);
static const uint8_t LORA_PRESET_DEFAULT = 1;   // Mid: what Greater Sydney and most of NSW use
uint8_t loraPresetIndex();                    // saved preset (clamped)
void loraPresetSave(uint8_t i);

struct RxPacket { uint8_t data[256]; size_t len; float rssi; float snr; uint32_t millis; };

class Radio {
public:
    bool begin(const LoRaParams &p);
    bool ok() const { return ok_; }
    void startReceive();
    bool poll(RxPacket &out);                  // next packet the radio task received, if any
    int  send(const uint8_t *data, size_t len); // queues the packet for the radio task (listen-before-talk, then transmit); 0 when queued
    void sleep();
    void selfTest(float tcxo = 0);             // logs chip errors, noise floor and receive counters; tcxo > 0 restarts the radio with that oscillator voltage first
    void end();                                // radio off: the chip goes into its sleep mode until begin() is called again
    const LoRaParams &params() const { return params_; }
    uint32_t rxCount() const { return rxCount_; }
    uint32_t txCount() const { return txCount_; }
private:
    volatile bool ok_ = false;
    void task();
    LoRaParams params_{};
    uint32_t rxCount_ = 0, txCount_ = 0;
};
extern Radio radio;
}
