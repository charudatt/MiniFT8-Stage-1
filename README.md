# MiniFT8

Stage 1 of a minimalistic FT8 receiver built on the ESP32-S3.

## Overview
Self-contained FT8 receiver using an ESP32-S3. Audio is sampled from a simple signal conditioner, decoded on the device, and displayed in a browser-based UI with a live waterfall. Optional CQ-only reporting to PSK Reporter is included. A transmit path (Si5351) is planned for Stage 2.

## Stage 1 Objectives
- On-device FT8 decoding (12 kHz)
- Web UI with Rx/Tx panels, waterfall, and level meter
- Optional PSK Reporter (CQ stations only)
- Modular design ready for future TX hardware

## Setup
1. Install the ESP32 Arduino core (3.x).
2. Open `firmware/MiniFT8/MiniFT8.ino` in the Arduino IDE.
3. Set your callsign and grid locator at the top of the sketch.
4. Board settings: ESP32S3 Dev Module, OPI PSRAM, 16 MB Flash, Huge APP partition.
5. Upload. On first boot, use the WiFiManager captive portal to join your network.

## Usage
- Browse to the IP address printed on the serial monitor.
- Adjust audio level so the header bar stays green.
- Enable the PSK Reporter checkbox only after callsign and grid are correct.

## Results
See `docs/Stage1_Documentation.md` for hardware notes, connection table, and test information.

## License
[TO FILL IN – e.g. MIT or GPL-3.0]

## Security
Never commit Wi-Fi passwords. Credentials are entered via WiFiManager and are not stored in this repository.
