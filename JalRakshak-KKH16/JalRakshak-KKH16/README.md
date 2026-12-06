# JalRakshak

**A low-cost smart retrofit that stops village water tanks from overflowing.**

Built for the **Kanniyakumari Hackathon, problem KKH-16: No-Overflow Overhead Tank (OHT)**, submitted by DRDA Kanniyakumari.

## The problem

Village overhead tanks are filled by pumps that the operator switches on and off by hand. If he is late or busy, the tank overflows and treated drinking water is wasted. There is also no easy way to know when a tank is empty or when the source is running low.

Field data from our Panchayat pump operator:

| Item | Value |
|---|---|
| OHTs in the Panchayat | 8 |
| Capacity of each OHT | 60,000 litres |
| Motor | 7 HP per OHT, about 20,000 L/hour |
| Houses served per OHT | about 50 (about 400 in total) |
| Overflow per fill (operator's estimate) | about 10 minutes |

Ten minutes of overflow wastes about **3,300 litres** (about 67 litres per house). If this happens once a day, that is roughly 12 lakh litres per tank per year, or about 97 lakh litres across the 8 tanks. The overflow frequency is an assumption and should be confirmed in the field.

## The solution: two ESP32 nodes that talk to each other

| Node | Where | Does what |
|---|---|---|
| **Tank node** ("Tanky") | At the overhead tank | Reads the tank FULL and LOW floats, decides when water is needed, asks the source node to pump, hosts the dashboard, sends phone alerts |
| **Source node** ("Welly") | At the well/sump, next to the motor | Checks the source float and switches the motor through its existing starter/contactor |

How it works:

1. **Tank low:** the tank node sees the low float and asks the source node for water.
2. **Source check:** the source node checks its own float: is there enough water?
3. **Enough water:** it starts the pump automatically. When the tank is full, the pump stops.
4. **Source dry:** the pump stays off (protecting it from dry running) and a phone alert goes to the operator and Panchayat. The operator switches on a backup pump to refill the source, and when the source has water the main pump restarts by itself.
5. **Safety:** if the link between the nodes is lost, or the pump runs too long without filling the tank, the source node stops the motor and an alert is sent.
6. **Manual control:** the dashboard lets the operator switch the pump ON or OFF whenever he wants.

The float cut-offs work without internet. Wi-Fi is only needed for the dashboard and phone alerts; the nodes talk to each other directly over ESP-NOW.

## Hardware (per tank, both nodes)

| Part | Purpose | Approx. cost (Rs) |
|---|---|---|
| 2 x ESP32 dev boards | Tank node and source node | 800-1,000 |
| Relay module + contactor interface | Switches the motor's existing starter (source node) | 400-700 |
| 3 float switches | Tank full, tank low (tank node), source level (source node) | 450-600 |
| 2 x power supply, enclosure, wiring, buzzer | Weatherproof install at both ends | 600-1,000 |
| **Total per tank** | | **about 2,300-3,300** |

See `requirements.txt` for the full list.

## Wiring

| Node | Signal | ESP32 pin | Notes |
|---|---|---|---|
| Tank | FULL float | GPIO 32 | Other leg to GND. Closed = water at the top |
| Tank | LOW float | GPIO 33 | Other leg to GND. Closed = water above the low mark |
| Tank | Buzzer | GPIO 27 | Optional |
| Source | Source float | GPIO 25 | Other leg to GND. Closed = source has enough water |
| Source | Relay IN | GPIO 26 | Relay drives the starter/contactor coil |

Floats use the ESP32's internal pull-ups, so no extra resistors are needed.

## Safety (please read)

- **Never switch a 7 HP motor directly with the relay module.** The relay should drive the coil of the motor's existing starter/contactor, which is rated for the load.
- Mains and motor wiring must be done by a **qualified electrician**.
- Keep the manual panel switch at the starter so supply is never lost if the electronics fail.
- Consider wiring the tank-full float in series with the contactor coil as an extra hardware backup.
- This firmware has **not been compiled or tested on real hardware yet**. Test with a bucket, a small pump (or an LED on the relay) first.

## Setup

1. Install the Arduino IDE and the **ESP32** board package.
2. **Tank node:** open `firmware/tank_node/tank_node.ino`. Copy `secrets_example.h` to `secrets.h` and fill in your Wi-Fi name, password, an ntfy topic and a dashboard PIN. Upload to the ESP32 at the tank.
3. **Source node:** open `firmware/source_node/source_node.ino` and upload to the ESP32 at the well.
4. **Channel:** ESP-NOW and Wi-Fi must share a channel. Set your router or hotspot to channel 1 (or change `ESPNOW_CHANNEL` in `jr_protocol.h` on **both** nodes to match). The tank node prints its Wi-Fi channel in the Serial Monitor and on the dashboard if it does not match.
5. Change `NET_KEY` in `jr_protocol.h` (same value in both folders) so only your two nodes talk to each other.
6. Open the tank node's IP address in a phone browser to see the dashboard, and install the free **ntfy** app and subscribe to your topic for alerts.

## Dashboard

A single clean page showing the tank level (Full / Medium / Low), source status, source-node link, pump ON/OFF, Auto/Manual mode and the last event. Big **Pump ON** and **Pump OFF** buttons give the operator manual control, protected by a PIN. Safety rules (tank full, source dry, link lost, max run time) still apply in manual mode.

## Settings you can change

`MAX_RUN_MS`, `RESTART_DELAY_MS`, `LINK_TIMEOUT_MS` and `RELAY_ACTIVE_LOW` in `source_node.ino`; `DEBOUNCE_MS`, `ESPNOW_CHANNEL` and `NET_KEY` in `jr_protocol.h`.

## Project structure

```
JalRakshak-KKH16/
  README.md
  requirements.txt
  LICENSE
  .gitignore
  firmware/
    tank_node/    tank_node.ino, jr_protocol.h, secrets_example.h
    source_node/  source_node.ino, jr_protocol.h
```

## Roadmap

- Bench prototype with two ESP32 boards, a bucket, a small pump and three floats
- Pilot on the 8 tanks of one Panchayat with the local electrician
- Multi-tank dashboard for Panchayat and DRDA officers
- Link level and fill-time logs to Panchayat water balance (KKH-13)

## Author

Subbiah Das I, ECE student, Kanyakumari.

## License

MIT, see `LICENSE`.
