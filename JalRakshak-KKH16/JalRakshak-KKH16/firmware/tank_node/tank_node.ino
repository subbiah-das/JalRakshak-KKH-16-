/*
  JalRakshak - TANK NODE ("Tanky")  - ESP32 at the overhead tank
  Reads tank FULL and LOW floats, decides when water is needed, asks the source node to pump,
  hosts the dashboard and sends phone alerts (ntfy).

  The source node ("Welly") checks the source level and switches the motor. Both enforce safety.
  Wiring: FULL float GPIO32, LOW float GPIO33 (other leg to GND), buzzer GPIO27.
*/
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include "secrets.h"
#include "jr_protocol.h"

const int PIN_TANK_FULL = 32, PIN_TANK_LOW = 33, PIN_BUZZER = 27;
const unsigned long SEND_EVERY_MS = 2000, LINK_TIMEOUT_MS = 30000, ALERT_GAP_MS = 20000;

FloatSensor tankFull, tankLow;
WebServer server(80);

bool autoMode = true, manualWant = false, refillPending = false;
bool lowAlertSent = false, offlineAlertSent = false, faultAlertSent = false;
unsigned long lastSend = 0, lastAlertAt = 0, lastWifiTry = 0, resetUntil = 0;
String lastEvent = "System started";

// Latest report from the source node
volatile bool srcOk = false, srcPump = false;
volatile uint8_t srcFault = 0;
volatile unsigned long lastSrcMsg = 0;

void onRecv(const uint8_t *data, int len) {
  if (len != sizeof(SourceMsg)) return;
  SourceMsg m; memcpy(&m, data, len);
  if (m.key != NET_KEY || m.type != MSG_SOURCE) return;
  srcOk = m.sourceOk; srcPump = m.pumpOn; srcFault = m.fault; lastSrcMsg = millis();
}

void sendAlert(const String &title, const String &msg) {
  lastEvent = msg;
  digitalWrite(PIN_BUZZER, HIGH); delay(300); digitalWrite(PIN_BUZZER, LOW);
  if (WiFi.status() != WL_CONNECTED) return;
  if (lastAlertAt != 0 && millis() - lastAlertAt < ALERT_GAP_MS) return;
  lastAlertAt = millis();
  WiFiClientSecure client; client.setInsecure();   // demo only; pin a certificate for production
  HTTPClient http;
  if (http.begin(client, String("https://ntfy.sh/") + NTFY_TOPIC)) { http.addHeader("Title", title); http.POST(msg); http.end(); }
}

bool linkUp() { return lastSrcMsg != 0 && millis() - lastSrcMsg < LINK_TIMEOUT_MS; }

void control() {
  tankFull.update(); tankLow.update();
  bool up = linkUp();
  bool want = false;

  if (tankFull.wet) {                         // full: never pump
    refillPending = false; lowAlertSent = false; want = false;
  } else if (autoMode) {
    if (!tankLow.wet) refillPending = true;   // water at/below the low mark -> a fill is needed
    if (refillPending) {
      if (up && srcOk && !srcFault) {
        want = true;
        if (lowAlertSent) { lowAlertSent = false; sendAlert("JalRakshak: supply resumed", "Source water is back. Pump restarted."); }
      } else if (up && !srcOk && !lowAlertSent) {
        lowAlertSent = true;
        sendAlert("JalRakshak: tank empty, source low", "Tank is empty and source water is low. Pump kept off. Please run the backup pump to refill the source.");
      }
    }
  } else {
    want = manualWant;                        // manual mode: operator decides (source node still protects the pump)
  }

  if (!up && millis() > 60000 && !offlineAlertSent) { offlineAlertSent = true; sendAlert("JalRakshak: source node offline", "No signal from the source node. Pump will stay off."); }
  if (up) offlineAlertSent = false;
  if (srcFault && !faultAlertSent) { faultAlertSent = true; sendAlert("JalRakshak: pump fault", "Pump ran too long without filling the tank. Check pipe/valve, then reset the fault."); }
  if (!srcFault) faultAlertSent = false;

  if (millis() - lastSend >= SEND_EVERY_MS) {   // heartbeat + command to the source node
    lastSend = millis();
    TankMsg m = {NET_KEY, MSG_TANK, (uint8_t)want, (uint8_t)autoMode, (uint8_t)tankFull.wet, (uint8_t)tankLow.wet,
                 (uint8_t)(millis() < resetUntil)};
    jrSend(&m, sizeof(m));
  }
}

const char PAGE[] PROGMEM = R"rawliteral(
<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>JalRakshak</title>
<style>
body{font-family:Arial,sans-serif;background:#f2f7fa;margin:0;padding:16px;color:#1f2937}
h1{color:#0b3c5d;font-size:22px;margin:0 0 12px}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 4px #0001}
.tank{width:110px;height:150px;border:3px solid #0b3c5d;border-radius:8px;position:relative;overflow:hidden;margin:auto}
.water{position:absolute;bottom:0;width:100%;background:#1ca7c4;transition:height .6s}
.row{display:flex;justify-content:space-between;margin:6px 0}
.big{font-size:20px;font-weight:bold;text-align:center;margin-top:8px}
button{width:48%;padding:14px;font-size:17px;border:0;border-radius:10px;color:#fff;background:#0b3c5d}
button.off{background:#b42318}button.alt{background:#5b6b7a;width:100%;margin-top:8px}
#msg{font-size:13px;color:#5b6b7a;min-height:18px;margin-top:8px}
</style></head><body>
<h1>JalRakshak</h1>
<div class="card"><div class="tank"><div class="water" id="w" style="height:0%"></div></div>
<div class="big" id="lvl">--</div></div>
<div class="card">
<div class="row"><span>Source water</span><b id="src">--</b></div>
<div class="row"><span>Source node</span><b id="link">--</b></div>
<div class="row"><span>Pump</span><b id="pump">--</b></div>
<div class="row"><span>Mode</span><b id="mode">--</b></div>
<div class="row"><span>Last event</span><b id="ev" style="text-align:right">--</b></div></div>
<div class="card">
<div style="display:flex;justify-content:space-between">
<button onclick="cmd('pump=on')">Pump ON</button><button class="off" onclick="cmd('pump=off')">Pump OFF</button></div>
<button class="alt" onclick="cmd('mode=toggle')">Switch Auto / Manual</button>
<button class="alt" onclick="cmd('reset=1')">Reset fault</button>
<div id="msg"></div></div>
<script>
let pin=sessionStorage.getItem('pin')||'';
async function cmd(q){
  if(!pin){pin=prompt('Enter PIN')||'';sessionStorage.setItem('pin',pin);}
  const r=await fetch('/cmd?'+q+'&pin='+encodeURIComponent(pin));
  if(r.status==403){sessionStorage.removeItem('pin');pin='';}
  document.getElementById('msg').textContent=await r.text();refresh();
}
async function refresh(){
  try{const s=await(await fetch('/status')).json();
  const h={FULL:100,MEDIUM:55,LOW:15};
  document.getElementById('w').style.height=(h[s.level]||0)+'%';
  document.getElementById('lvl').textContent='Tank: '+s.level;
  document.getElementById('src').textContent=s.link?(s.source?'OK':'LOW'):'--';
  document.getElementById('link').textContent=s.link?'Online':'OFFLINE';
  document.getElementById('pump').textContent=s.pump?'ON':'OFF';
  document.getElementById('mode').textContent=s.auto?'Auto':'Manual';
  document.getElementById('ev').textContent=s.event;}catch(e){}
}
setInterval(refresh,2000);refresh();
</script></body></html>
)rawliteral";

void handleRoot() { server.send_P(200, "text/html", PAGE); }

void handleStatus() {
  const char *level = tankFull.wet ? "FULL" : (tankLow.wet ? "MEDIUM" : "LOW");
  String j = String("{\"level\":\"") + level + "\",\"source\":" + (srcOk ? "true" : "false") +
             ",\"link\":" + (linkUp() ? "true" : "false") + ",\"pump\":" + (srcPump ? "true" : "false") +
             ",\"auto\":" + (autoMode ? "true" : "false") + ",\"event\":\"" + lastEvent + "\"}";
  server.send(200, "application/json", j);
}

void handleCmd() {
  if (server.arg("pin") != DASH_PIN) { server.send(403, "text/plain", "Wrong PIN"); return; }
  String out = "OK";
  if (server.hasArg("pump")) {
    if (server.arg("pump") == "on") {
      if (tankFull.wet) out = "Tank is already full";
      else if (!linkUp()) out = "Source node is offline";
      else if (!srcOk) out = "Source water is low";
      else { autoMode = false; manualWant = true; out = "Manual mode: pump ON requested"; }
    } else { autoMode = false; manualWant = false; out = "Manual mode: pump OFF"; }
  } else if (server.hasArg("mode")) {
    autoMode = !autoMode; manualWant = false; out = autoMode ? "Auto mode" : "Manual mode";
  } else if (server.hasArg("reset")) {
    resetUntil = millis() + 6000; lowAlertSent = false; out = "Fault reset sent";
  }
  lastEvent = out;
  server.send(200, "text/plain", out);
}

bool tryWifi(unsigned long ms) {
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long t = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t < ms) delay(250);
  if (WiFi.status() == WL_CONNECTED) return true;
  WiFi.disconnect(); jrSetChannel();          // no Wi-Fi: stay on the ESP-NOW channel so the nodes still talk
  return false;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW);
  tankFull.begin(PIN_TANK_FULL); tankLow.begin(PIN_TANK_LOW);
  WiFi.mode(WIFI_STA);
  bool ok = tryWifi(10000);
  if (ok) {
    Serial.print("IP: "); Serial.println(WiFi.localIP());
    Serial.print("Wi-Fi channel: "); Serial.println(WiFi.channel());
    if (WiFi.channel() != ESPNOW_CHANNEL) lastEvent = "Set ESPNOW_CHANNEL to " + String(WiFi.channel()) + " on both nodes";
  }
  if (!jrEspNowBegin(onRecv)) lastEvent = "ESP-NOW failed to start";
  server.on("/", handleRoot); server.on("/status", handleStatus); server.on("/cmd", handleCmd);
  server.begin();
}

void loop() {
  control();
  server.handleClient();
  if (WiFi.status() != WL_CONNECTED && millis() - lastWifiTry > 300000) { lastWifiTry = millis(); tryWifi(8000); }
  delay(20);
}
