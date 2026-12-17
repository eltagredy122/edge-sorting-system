# Automated Color-Based Waste Sorting System (ESP32-S3-CAM + ESP32)

An automated dual-board color sorting system that detects **red** and **blue** objects placed on a top tilting tray using computer vision on an **ESP32-S3-CAM**, transmits sort commands wirelessly over **Wi-Fi UDP**, and actuates a top-mounted servo via an **ESP32 DevKit V1** to drop items into internal collection bins.

---

## System Overview

1. **Image Capture & ROI:** The `ESP32-S3-CAM` captures frames in `RGB565` format using `esp32-camera` and crops processing to a central Region of Interest (`ROI`) covering only the tilting tray.
2. **HSV Color Detection:** Each pixel inside the `ROI` is converted from `RGB` to `HSV` to separate color hue from lighting intensity:
   - **Red (all shades):** `Hue` `332°–16°`
   - **Blue (all shades):** `Hue` `182°–262°`
   - **Wood exclusion:** `Hue` `22°–55°` (ignores the wooden enclosure)
   - **Noise filtering:** Minimum saturation `> 20%`
3. **Detection Threshold & Stability:** Sorting triggers only when matching pixels reach **5%** (`0.045f` in code) of the `ROI` across **3 consecutive frames (`3/3`)**.
4. **Settling & Cooldown Timing:**
   - `SETTLE_DELAY_MS = 1500` (1.5 s) waits after initial detection so the object rests on the stand and the hand moves clear.
   - `COOLDOWN_MS = 3000` (3 s) blocks repeated triggers after a sort completes.
5. **Wireless Communication:** Sends `"RED"` or `"BLUE"` packets via `WiFiUDP` from the camera board to the receiver board's local IP address.
6. **Direct Servo Actuation:** The `ESP32 DevKit V1` receives the UDP command and drives the servo on pin `D13` using direct `sorterServo.write()` commands (no smoothing) so items slide cleanly off the tray without sticking.

---

## Hardware Architecture

| Component | Role | Key Notes |
| --- | --- | --- |
| **ESP32-S3-CAM** | Vision sensor & UDP sender | Flashed via the `UART` USB-C port (`ESP32S3 Dev Module`) |
| **ESP32 DevKit V1** | UDP receiver & servo controller | Flashed as `ESP32 Dev Module` |
| **Servo Motor** | Top-mounted tilting actuator | Signal on `D13`; `90°` neutral, `145°` red (right), `35°` blue (left) |
| **Wooden Enclosure** | Housing & internal bins | Closed side walls, perforated tilting tray, center divider, two internal bins (Red right / Blue left) |
| **Breadboard & Jumpers** | Signal & power wiring | Connections: `VIN`, `GND`, and `D13` signal |
| **Dual USB Power** | Independent power rails | `5V / 2A` adapter (tested: Samsung `EP-TA200`) for `ESP32 DevKit V1` + servo; `5V / 1A` adapter (tested: Apple `A1399`) for `ESP32-S3-CAM` |

> **Why separate power supplies?** Moving the servo creates short current spikes that can brown out or restart the camera board if both share a weak single supply.

---

## Wiring Summary

| Servo Wire | ESP32 DevKit V1 / Breadboard |
| --- | --- |
| Signal (Orange) | `D13` |
| Power (Red) | `VIN` (`5V` rail) |
| Ground (Brown) | `GND` |

---

## Repository Structure

```text
.
├── esp32_s3_cam_sender.ino    # Camera capture, ROI, HSV detection, timing & UDP sender
├── esp32_wifi_receiver.ino    # UDP listener & direct servo control (ESP32Servo)
└── README.md
```

---

## Setup & Flashing (Arduino IDE)

### 1. Required Libraries & Boards
- **Board Package:** `esp32` by Espressif Systems (includes `esp32-camera` and `WiFiUDP`)
- **Library:** `ESP32Servo` (supports `LEDC` / `MCPWM` PWM channels on ESP32 boards)

### 2. Configure Network Parameters
Before uploading, update the Wi-Fi credentials (`ssid`, `password`) and the receiver's local IP address (`udpAddress`) in the sketches so both boards connect to the same network. *(Never commit real Wi-Fi passwords to a public repository.)*

### 3. Upload Firmware
1. **`esp32_wifi_receiver.ino`**
   - Board: `ESP32 Dev Module`
   - Connect via USB, upload, and open Serial Monitor to note the assigned local IP address.
2. **`esp32_s3_cam_sender.ino`**
   - Board: `ESP32S3 Dev Module`
   - Plug into the `UART` USB-C port (use the same port when powering from a wall adapter).
   - Set `udpAddress` to match the receiver IP, then upload.

### 4. Standalone Power Launch
- Power the `ESP32 DevKit V1` + servo with the `5V / 2A` adapter and the `ESP32-S3-CAM` with the `5V / 1A` adapter.
- If a board stalls on cold boot, press `RST` / `EN` once after both supplies are connected.
- Ensure the Wi-Fi router or hotspot used during configuration is active so UDP packets reach the receiver.

---

## Team Roles (10-Member Division)

| # | Module / Role | Scope |
| --- | --- | --- |
| 1 | Camera Config & ROI | `ESP32-S3-CAM` initialization, `RGB565` config, central `ROI` bounds |
| 2 | Color Space & HSV | `RGB` to `HSV` conversion, red/blue hue ranges, wood color exclusion |
| 3 | Thresholding & Filtering | Saturation filter (`> 20%`), `5%` coverage threshold, multi-frame stability |
| 4 | Timing & State Machine | `SETTLE_DELAY_MS` (1.5 s) and `COOLDOWN_MS` (3 s) logic |
| 5 | Wireless Comms (UDP) | Wi-Fi connection setup and `WiFiUDP` packet transmission |
| 6 | Receiver & Actuator Control | `ESP32 DevKit V1` UDP listener, `ESP32Servo` setup on `D13`, direct angles |
| 7 | Electronics & Power | Breadboard wiring (`VIN`, `GND`, `D13`) and dual-adapter power isolation |
| 8 | Enclosure & Internal Bins | Wooden chassis, center divider, internal red/blue collection bins |
| 9 | Top Servo & Tray Mechanism | Top-mounted servo bracket, tilting linkage, camera stand alignment |
| 10 | Testing & Documentation | Multi-shade/lighting calibration, latency tests, block diagram & docs |

---

## Known Limitations & Future Improvements

- **Static IP & Router Dependency (UDP):** Restarting a router or mobile hotspot can reassign the receiver's IP and break communication. *Upgrade path:* Migrate to Espressif **ESP-NOW** for direct board-to-board communication with no router or IP dependency.
- **`RGB565` PSRAM Overhead:** Uncompressed `RGB` formats place heavier load on `PSRAM` when Wi-Fi is active; frame resolution should remain bounded to avoid dropped data.
- **Lighting Sensitivity:** Strong warm lamps or direct sunlight shift `Auto White Balance` and affect `HSV` wood exclusion. *Upgrade path:* Mount a constant LED ring over the tray and lock `AWB`.
- **Servo Current Path & Mechanical Shock:** Routing servo power through the dev board's `VIN` trace is risky under heavy loads, and instant step commands accelerate gear wear. *Upgrade path:* Feed `+5V` directly to the servo (sharing only `GND` with the ESP32) and evaluate controlled ramp speeds.

---

## Technical References

- [espressif/esp32-camera (GitHub)](https://github.com/espressif/esp32-camera)
- [ESP32Servo Library — Arduino Documentation](https://docs.arduino.cc/libraries/esp32servo/)
- [ESP-NOW Protocol — Espressif ESP-IDF Docs](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html)
