# MiniFT8 – Stage 1

**Author:** [CALLSIGN]  
**Date:** [TO FILL IN]  
**Version:** Stage 1  
**Hardware:** ESP32-S3 DevKitC-1 (N16R8)  
**Mode:** FT8 receive (20 m)

---

## 1. Project Title and Overview

**MiniFT8** is a low-cost, self-contained FT8 receiver built around an ESP32-S3. It is aimed at amateur radio operators who want an on-device decoder with a browser-based interface, without relying on a PC for decoding.

In Stage 1 the ESP32-S3 joins an existing Wi-Fi network, samples audio from a signal-conditioning front-end, decodes FT8 messages on the device, and displays them in a web page. A live waterfall, receive-level indicator, and optional PSK Reporter reporting of CQ stations are included.

The design is intentionally modular so that a transmitter path (Si5351 LO/TX and T/R switching) can be added in Stage 2 without redesigning the receive chain or the web interface.

This document describes the Stage 1 hardware, firmware, web UI, and operating procedures for experienced hams who may be new to the ESP32.

---

## 2. Project Objectives

### Stage 1 goals
- Receive and decode FT8 on 20 m using an ESP32-S3.
- Provide a browser-based UI (Rx/Tx panels, waterfall, level meter) hosted on the ESP32.
- Report heard CQ stations to PSK Reporter (optional, off by default).
- Keep the design simple enough to build and modify with common amateur-radio parts.

### Longer-term goals
- Add transmit capability (Si5351 clock generator, T/R relay, power amplifier).
- Support additional bands and modes.
- Improve the web UI (settings page, logging, band switching).
- Publish complete hardware and firmware so other operators can build and extend it.

---

## 3. Achievements So Far (Stage 1)

| Milestone | Status |
|-----------|--------|
| Wi-Fi STA connection (WiFiManager) | Done |
| Continuous 12 kHz audio sampling from GPIO4 (ADC) | Done |
| On-device FT8 decoding (ft8_lib) | Done |
| Web UI with Rx and Tx panels | Done |
| Live waterfall display | Done |
| Receive-level bar in header | Done |
| Auto-scroll of message list | Done |
| PSK Reporter (CQ-only, optional) | Done |
| NTP time sync (UTC, displayed in UI) | Done |
| Configurable callsign and grid locator | Done |
| Persistent PSK Reporter enable flag | Done |
| Si5351 LO / TX path | Planned (Stage 2) |
| Full transceiver (T/R switching, PA) | Planned (Stage 2) |
| Settings page in web UI | Planned |
| Multi-band support | Planned |

---

## 4. Signal Conditioner

### Function
The signal conditioner takes line-level or headphone-level audio from a receiver (or a PC playing a recorded FT8 signal) and converts it to a signal that the ESP32-S3 ADC can safely digitize. It performs DC blocking, bias to mid-rail, low-pass filtering, and current limiting.

### Block diagram

```mermaid
flowchart LR
    A[Audio source<br/>PC / RX line-out] --> B[1 µF DC block]
    B --> C[10 kΩ / 10 kΩ<br/>bias divider from 3.3 V]
    C --> D[4.7 kΩ series]
    D --> E[10 nF to GND<br/>low-pass]
    E --> F[GPIO4<br/>ADC1_CH3<br/>ESP32-S3]
```

*[Figure 1: Signal conditioner schematic]*

![MiniFT8 Audio Signal Conditioner](signal_conditioner.jpg)

*Caption: Audio signal conditioner from receiver/PC line-out to ESP32-S3 GPIO4 (ADC1_CH3). 1 µF DC block, 10 kΩ/10 kΩ bias to ~1.65 V, 4.7 kΩ series, 10 nF low-pass.*

### Levels, impedance, and protection
- **Input:** Line or headphone level from a receiver or PC. [TO FILL IN: measured typical peak-to-peak voltage at the input jack]
- **DC block:** 1 µF capacitor removes any DC offset from the source.
- **Bias:** 10 kΩ / 10 kΩ divider from 3.3 V sets the ADC input near mid-scale (~1.65 V).
- **Series resistor:** 4.7 kΩ limits current into the ADC pin.
- **Low-pass filter:** 10 nF to ground with the series resistor provides basic anti-alias filtering.
- **Protection:** The series resistor and the ESP32’s internal clamping diodes provide basic protection. Do not apply signals outside 0–3.3 V. [TO FILL IN: any additional clamping diodes or isolation transformer used]
- **Output to ESP32:** Biased AC signal on GPIO4 (ADC1_CH3), 0–3.3 V range.

---

## 5. ESP32-S3 Connection Table

| Signal | ESP32-S3 Pin | Direction | Voltage | Function |
|--------|--------------|-----------|---------|----------|
| I2C SCL | GPIO 8 | Out | 3.3 V | Si5351 clock (Stage 2) |
| I2C SDA | GPIO 9 | I/O | 3.3 V | Si5351 clock (Stage 2) |
| Audio ADC | GPIO 4 (ADC1_CH3) | In | 0–3.3 V | Conditioned audio input |
| Relay Rx/Tx | GPIO 48 | Out | 3.3 V | Active LOW = Rx (Stage 2 T/R) |
| Status LED | GPIO 41 | Out | 3.3 V | Status indicator |
| [TO FILL IN] | [TO FILL IN] | [TO FILL IN] | [TO FILL IN] | [TO FILL IN] |

All listed pins have been confirmed free of strapping, USB, and PSRAM conflicts on the ESP32-S3 DevKitC-1.

---

## 6. Web UI

The ESP32-S3 hosts a single-page web interface (standard Arduino `WebServer`). Open a browser to the IP address shown on the serial monitor after boot.

### Features currently implemented
- Header showing callsign, grid locator, UTC time, and receive-level bar.
- PSK Reporter enable checkbox (state saved across reboots).
- Side-by-side Rx and Tx panels.
- Rx panel: time, Δ (DT), frequency, and message; CQ rows highlighted; auto-scroll with “jump to latest”.
- Tx panel: placeholder text area (Stage 2).
- Full-width scrolling waterfall (canvas, newest data at the bottom).
- Bottom row of placeholder function buttons (Stage 2).

### Screenshots
*[Figure 2: Dashboard]*

![MiniFT8 Web Dashboard](dashboard.jpg)

*Caption: Main web UI showing Rx/Tx panels with sample FT8 messages, waterfall, header (callsign, grid, PSK Reporter toggle, level meter), and function buttons.*

*[Figure 3: Header detail]*  
*Caption: Callsign, grid, PSK Reporter toggle, and receive-level bar.*  
[TO FILL IN: insert screenshot]

*[Figure 4: Waterfall]*  
*Caption: Live waterfall display.*  
[TO FILL IN: insert screenshot]

---

## 7. Important Parameters to Change Before Flashing

| Parameter | File / Location | Default | Recommended | Explanation |
|-----------|-----------------|---------|-------------|-------------|
| Wi-Fi SSID / password | WiFiManager (first boot captive portal) | (none) | Your network | Set via the captive portal; do not hard-code in source. |
| `MY_CALLSIGN` | Top of `.ino` | `VU2UPX` | Your callsign | Used in the header and PSK Reporter. |
| `MY_GRID` | Top of `.ino` | `MK69` | Your 4- or 6-character grid | Maidenhead locator. |
| `DIAL_FREQ_HZ` | Top of `.ino` | `14074000` | Band dial frequency | Used for PSK Reporter frequency calculation. |
| `PSK_HOST` / `PSK_PORT` | Top of `.ino` | `report.pskreporter.info:4739` | Leave as-is | PSK Reporter UDP endpoint. |
| Audio sample rate | `adc_audio` / decoder | 12 kHz | 12 kHz | Required by the FT8 decoder. |
| ADC calibration / scaling | `decode` path | [TO FILL IN] | [TO FILL IN] | Adjust if waterfall or decode sensitivity is poor. |
| PSK Reporter enable | Web UI checkbox (stored in Preferences) | Off | Off until tested | Enable only after callsign and grid are correct. |

### Security warning
**Never commit real Wi-Fi passwords, API keys, or other secrets to a public GitHub repository.**  
Use WiFiManager (or a local `secrets.h` that is listed in `.gitignore`) for credentials. The callsign and grid are not secret, but passwords must stay private.

---

## 8. Hardware Interfacing to a Sound Source

### (a) Homebrew direct-conversion receiver
1. Take audio from the receiver’s audio output (after the AF amplifier or from a dedicated line-out if available).
2. Feed it into the signal conditioner input (see Section 4).
3. Keep grounds common but short. If hum appears, insert a 1:1 audio isolation transformer between the receiver and the conditioner.
4. Start with low volume and raise it until the web UI level bar is in the green region (roughly 8–35 mV rms at the ADC).
5. [TO FILL IN: exact connector type and any additional attenuation used]

*[Figure 5: Homebrew RX connection]*  
*Caption: Connection from homebrew DC receiver audio output through optional isolation transformer to the signal conditioner.*  
[TO FILL IN: insert diagram or photo]

### (b) Commercial transceiver (ACC / line-out)
1. Use the transceiver’s line-out, data-out, or ACC audio pin (consult the radio manual for the correct pin and level).
2. Insert a 1:1 audio isolation transformer to avoid ground loops.
3. If the radio’s output is hot, add a resistive attenuator (example: 10 kΩ series + 1 kΩ to ground) before the signal conditioner. [TO FILL IN: measured level and final attenuator values]
4. Connect the attenuated, isolated audio to the signal conditioner input.
5. Adjust the radio’s line-out level (or the attenuator) so the web UI level bar stays in the green zone. Avoid clipping (red / “too high”).

*[Figure 6: Commercial radio connection]*  
*Caption: Isolated and attenuated connection from a commercial transceiver ACC/line-out to the ESP32-S3 signal conditioner.*  
[TO FILL IN: insert diagram or photo]

### Safety notes
- Never connect a speaker-level output directly to the signal conditioner.
- Confirm that no DC voltage above a few hundred millivolts is present on the audio line before connecting.
- Use an isolation transformer when the radio and the ESP32 are powered from different sources.

---

## 9. PSK Reporter Feature

### How it works
When the PSK Reporter checkbox is enabled, the firmware examines each decoded message. Only messages that are general CQ calls (e.g. `CQ …`, `CQ DX …`, `CQ 20M …`) are reported. The heard station’s callsign is extracted and a UDP packet is sent to `report.pskreporter.info:4739`.

### Data fields sent
- Reporter callsign and grid (from configuration)
- Heard callsign
- Frequency (dial frequency + audio offset)
- Mode (`FT8`)
- SNR (currently derived from decoder score as a proxy) [TO FILL IN: replace with true SNR if available]
- Timestamp (UTC from NTP)

### Configuration steps
1. Set `MY_CALLSIGN` and `MY_GRID` at the top of the sketch and re-flash.
2. Confirm they appear in the web UI header.
3. Enable the “PSK Reporter” checkbox.
4. Decode some CQ stations.
5. After a short delay, search for your callsign on [pskreporter.info](https://pskreporter.info).

### Verification
- Serial monitor shows `PSK Reporter: sent <CALL>` on successful transmission.
- The station appears on the PSK Reporter map/list under your callsign.

### Rate limits and etiquette
- Reports are sent only for CQ calls, not for QSOs in progress.
- Do not enable reporting until your callsign and grid are correct.
- The implementation sends one UDP packet per CQ; this is well within normal amateur use. Avoid continuous test transmissions that would flood the server.

---

## 10. Testing and Results

### Procedures performed
- Continuous 12 kHz ADC capture and buffer fill verified.
- FT8 decoding tested with both live signals and recorded audio.
- Web UI tested for message display, auto-scroll, level bar, and waterfall.
- PSK Reporter path tested with CQ messages (UDP transmission confirmed on Serial).

### Measured results
- [TO FILL IN: typical decode rate, waterfall SNR range, ADC rms values observed]
- [TO FILL IN: any specific strong/weak signal results]

### Known issues
- Waterfall previously reset on full page reload; fixed by updating the message table via JSON.
- True SNR is not yet available from the decoder; score is used as a proxy for PSK Reporter.
- [TO FILL IN: any remaining issues]

---

## 11. Known Limitations and Next Steps (Stage 2 Preview)

### Limitations (Stage 1)
- Receive only (no transmit).
- Single band (20 m FT8) hard-coded for PSK Reporter frequency.
- No persistent log of decoded messages (only the on-screen buffer).
- Waterfall is a simple magnitude display, not a calibrated spectrogram.

### Stage 2 preview
- Si5351-based LO and transmit chain.
- T/R relay control (GPIO 48 already assigned).
- Settings page for callsign, grid, band, and other parameters.
- Improved SNR reporting.
- Optional logging.

---

## 12. Safety, Licensing and Legal Notes

- **Licensing:** Transmitting on amateur frequencies requires a valid amateur radio licence for your country. Stage 1 is receive-only; Stage 2 transmit features must only be used by licensed operators on authorised bands and modes.
- **RF exposure:** When a transmitter is added, follow local RF-exposure rules and keep antennas at a safe distance.
- **Electrical safety:** The ESP32-S3 and signal conditioner operate at low voltage. Still observe normal precautions with any external power supplies or radios.
- **ESD:** Handle the ESP32-S3 module with normal ESD care, especially when connecting I2C or GPIO lines.

---

## 13. Repository Structure and How to Contribute

### Suggested layout
```
/firmware     – Arduino sketch and supporting source
/hardware     – schematics, PCB, signal-conditioner notes
/web-ui       – (generated on-device; optional extracted HTML/CSS/JS)
/docs         – this document and additional guides
/images       – screenshots and diagrams
/test_signal  – sample FT8 audio for testing
```

### Contribution guidelines
- Open an issue or pull request with a clear description.
- Keep changes focused (firmware, hardware, or docs).
- Do not commit Wi-Fi passwords or other secrets.
- Test receive functionality before submitting decoder or UI changes.
- [TO FILL IN: any specific coding style or branch policy]

---

## 14. License and Acknowledgements

**License:** [TO FILL IN: e.g. MIT or GPL-3.0]

### Acknowledgements
- ft8_lib and related FT8 decoding work.
- ESP32 Arduino core and WiFiManager.
- PSK Reporter network and its operators.
- [TO FILL IN: other libraries, individuals, or projects]

---

*End of Stage 1 documentation.*
