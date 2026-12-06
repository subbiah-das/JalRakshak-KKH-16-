/*
  JalRakshak - SOURCE NODE ("Welly") - ESP32 at the well/sump, next to the motor
  Checks the source water level and switches the motor through its EXISTING starter/contactor
  (relay -> contactor coil; never switch the motor directly with the relay).

  The pump runs ONLY when ALL of these are true:
    - the tank node said "run" in the last 30 s (link alive)
    - the tank is not full
    - the source has enough water (dry-run protection)
    - no fault lock, and the motor has rested for at least 60 s
  It also stops after MAX_RUN_MS without the tank filling (fault lock until reset from the dashboard).

  Wiring: source float GPIO25 (other leg to GND), relay IN GPIO26.
*/
#include "jr_protocol.h"

const int PIN_SOURCE = 25, PIN_RELAY = 26;
const bool RELAY_ACTIVE_LOW = false;
const unsigned long MAX_RUN_MS = 4UL * 60 * 60 * 1000;   // a 60,000 L fill at 20,000 L/h takes ~3 h
const unsigned long RESTART_DELAY_MS = 60UL * 1000;
const unsigned long LINK_TIMEOUT_MS = 30000, SEND_EVERY_MS = 2000;

FloatSensor src;
volatile bool wantPump = false, tankFullRemote = false, resetReq = false;
volatile unsigned long lastTankMsg = 0;
bool pumpOn = false, faultLock = false;
unsigned long pumpStart = 0, pumpStopAt = 0, lastSend = 0;

void onRecv(const uint8_t *data, int len) {
  if (len != sizeof(TankMsg)) return;
  TankMsg m; memcpy(&m, data, len);
  if (m.key != NET_KEY || m.type != MSG_TANK) return;
  wantPump = m.wantPump; tankFullRemote = m.tankFull;
  if (m.resetFault) resetReq = true;
  lastTankMsg = millis();
}

void relayWrite(bool on) { digitalWrite(PIN_RELAY, (on ^ RELAY_ACTIVE_LOW) ? HIGH : LOW); }
void stopPump() { if (pumpOn) { pumpOn = false; relayWrite(false); pumpStopAt = millis(); } }

void setup() {
  Serial.begin(115200);
  pinMode(PIN_RELAY, OUTPUT); relayWrite(false);      // pump OFF at boot
  src.begin(PIN_SOURCE);
  WiFi.mode(WIFI_STA); WiFi.disconnect(); jrSetChannel();
  if (!jrEspNowBegin(onRecv)) Serial.println("ESP-NOW failed to start");
}

void loop() {
  src.update();
  bool linkUp = lastTankMsg != 0 && millis() - lastTankMsg < LINK_TIMEOUT_MS;
  if (resetReq) { faultLock = false; resetReq = false; }

  bool allowed = linkUp && wantPump && !tankFullRemote && src.wet && !faultLock;
  if (pumpOn) {
    if (!allowed) stopPump();                                   // link lost, tank full, source dry, or told to stop
    else if (millis() - pumpStart > MAX_RUN_MS) { stopPump(); faultLock = true; }
  } else if (allowed && (pumpStopAt == 0 || millis() - pumpStopAt >= RESTART_DELAY_MS)) {
    pumpOn = true; pumpStart = millis(); relayWrite(true);
  }

  if (millis() - lastSend >= SEND_EVERY_MS) {
    lastSend = millis();
    SourceMsg m = {NET_KEY, MSG_SOURCE, (uint8_t)src.wet, (uint8_t)pumpOn, (uint8_t)faultLock,
                   (uint16_t)(pumpOn ? (millis() - pumpStart) / 60000UL : 0)};
    jrSend(&m, sizeof(m));
  }
  delay(20);
}
