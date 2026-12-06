// Shared by tank_node and source_node. Keep an identical copy in both folders.
#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>

#define ESPNOW_CHANNEL 1        // must equal the Wi-Fi channel of the router/hotspot the tank node joins
#define NET_KEY 0x4A520001UL    // shared key so the nodes ignore other ESP-NOW traffic; change it

enum : uint8_t { MSG_TANK = 1, MSG_SOURCE = 2 };

// Tank node -> source node (heartbeat every 2 s)
struct __attribute__((packed)) TankMsg {
  uint32_t key; uint8_t type;
  uint8_t wantPump;    // 1 = please run the pump, 0 = stop
  uint8_t autoMode; uint8_t tankFull; uint8_t tankLow;
  uint8_t resetFault;  // 1 = clear the fault lock
};
// Source node -> tank node (every 2 s)
struct __attribute__((packed)) SourceMsg {
  uint32_t key; uint8_t type;
  uint8_t sourceOk;    // 1 = enough water in the source
  uint8_t pumpOn; uint8_t fault;  // fault 1 = ran too long without filling
  uint16_t runMin;
};

// ---- Float switch with debounce (switch closes to GND when water is present) ----
static const unsigned long DEBOUNCE_MS = 3000;
struct FloatSensor {
  int pin; bool wet; bool lastRaw; unsigned long changedAt;
  void begin(int p) { pin = p; pinMode(pin, INPUT_PULLUP); lastRaw = (digitalRead(pin) == LOW); wet = lastRaw; changedAt = millis(); }
  void update() {
    bool r = (digitalRead(pin) == LOW);
    if (r != lastRaw) { lastRaw = r; changedAt = millis(); }
    else if (r != wet && millis() - changedAt >= DEBOUNCE_MS) wet = r;
  }
};

// ---- ESP-NOW helpers (work on ESP32 Arduino core 2.x and 3.x) ----
static void (*jrHandler)(const uint8_t *, int) = nullptr;
#if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
static void jrRawRecv(const esp_now_recv_info_t *, const uint8_t *d, int l) { if (jrHandler) jrHandler(d, l); }
#else
static void jrRawRecv(const uint8_t *, const uint8_t *d, int l) { if (jrHandler) jrHandler(d, l); }
#endif

static void jrSetChannel() { esp_wifi_set_channel(ESPNOW_CHANNEL, WIFI_SECOND_CHAN_NONE); }

static bool jrEspNowBegin(void (*handler)(const uint8_t *, int)) {
  jrHandler = handler;
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_recv_cb(jrRawRecv);
  esp_now_peer_info_t p; memset(&p, 0, sizeof(p));
  memset(p.peer_addr, 0xFF, 6); p.channel = 0; p.encrypt = false;   // broadcast peer
  esp_now_add_peer(&p);
  return true;
}
static void jrSend(const void *d, size_t n) {
  static const uint8_t b[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
  esp_now_send(b, (const uint8_t *)d, n);
}
