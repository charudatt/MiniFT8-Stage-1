# Standalone FT8 receiver

ESP32-S3 N16R8 (PSRAM needed). Audio in on GPIO4 through the circuit in `audio_input_stripboard.png`.

**Arduino IDE settings**
- Board: ESP32S3 Dev Module
- Flash Size: 16MB
- PSRAM: OPI PSRAM
- Partition Scheme: 16M Flash (3MB APP/9.9MB FATFS)
- USB CDC On Boot: Disabled (use the UART socket)

No extra libraries needed. Serial Monitor: 115200.

**First run**
1. Join the Wi-Fi network `FT8-ESP32-S3`, password `ft8setup`.
2. Open http://192.168.4.1 and enter your 2.4 GHz Wi-Fi details.
3. The board restarts and prints its web page address.

Wi-Fi sets the clock and shows the decodes.

**Test:** feed the PC headphone output to the audio input and run `test_signal/PLAY_FT8_TEST.bat` (needs Python).
Do not transmit the test signal.

**Audio level:** 10 to 300 mV rms on the web page is about right.

Uses ft8_lib by Karlis Goba and KISS FFT by Mark Borgerding. See `licenses`.
