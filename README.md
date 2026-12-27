# MiniFT8

Stage 1 of a minimalistic FT8 receiver built on the ESP32-S3.

## Overview
Self-contained FT8 receiver using an ESP32-S3. Audio is sampled from a simple signal conditioner, decoded on the device, and displayed in a browser-based UI with a live waterfall. Optional CQ-only reporting to PSK Reporter is included. A transmit path (Si5351) is planned for Stage 2.

## Web Dashboard

![MiniFT8 Web Dashboard](dashboard.jpg)

*Sample view of the Stage 1 web UI with dummy FT8 messages, waterfall, level meter, and PSK Reporter toggle.*

## Signal Conditioner

![Signal Conditioner Schematic](signal_conditioner.jpg)

*Audio input conditioner: 1 µF DC block → 10 kΩ/10 kΩ bias from 3.3 V → 4.7 kΩ series + 10 nF to GND → ESP32-S3 GPIO4 (ADC1_CH3).*

## Stage 1 Objectives
- On-device FT8 decoding (12 kHz)
- Web UI with Rx/Tx panels, waterfall, and level meter
- Optional PSK Reporter (CQ stations only)
- Modular design ready for future TX hardware

## Setup
1. Install the ESP32 Arduino core (3.x).
2. Open the sketch in the Arduino IDE.
3. Set your callsign and grid locator at the top of the sketch.
4. Board settings: ESP32S3 Dev Module, OPI PSRAM, 16 MB Flash, Huge APP partition.
5. Upload. On first boot, use the WiFiManager captive portal to join your network.

## Usage
- Browse to the IP address printed on the serial monitor.
- Adjust audio level so the header bar stays green.
- Enable the PSK Reporter checkbox only after callsign and grid are correct.

## Documentation
See `FT8_Stage1_Documentation.md` (or the Word version) for full hardware notes, connection table, and build details.

## License
[TO FILL IN – e.g. MIT or GPL-3.0]

## Security
Never commit Wi-Fi passwords. Credentials are entered via WiFiManager and are not stored in this repository.
