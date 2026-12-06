# Audio Intercom for Apple Home

![License: MIT](https://img.shields.io/badge/license-MIT-blue)
![Platform: ESP32-C3](https://img.shields.io/badge/platform-ESP32--C3-informational)
![Amplifier: MAX98357A](https://img.shields.io/badge/amplifier-MAX98357A-informational)
![HomeBridge: camera-ui](https://img.shields.io/badge/HomeBridge-camera--ui-success)

This repository contains the firmware for the playback endpoint of a two-way audio intercom compatible with Apple Home. The device receives the return audio stream (your voice from the iPhone) from HomeBridge over UDP and plays it through a MAX98357A amplifier. If you have any questions, feel free to ask them in my [Telegram channel](https://t.me/drone_tales).

**Components used**

You can use **any** ESP32 in this project, but I used ESP32C3-12F with 2Mb flash. The board has 1 RGB, 1 Yellow, and 1 white LEDs on-board. The firmware itself is not C3-specific, but the pin map below and the Arduino IDE settings are defined for this board, so **pay attention to the LED and I2S pins if you use another board.**  

- ESP32C3-12F (or any other ESP32) board - 1 pc.
- MAX98357A I2S DAC/amplifier - 1 pc.
- Speaker, 4-8 Ohm, 2-3 W - 1 pc.
- 5V 1A power supply - 1 pc.

**Arduino libraries used**

- esp32 by Espressif Systems (board) - the sketch builds with core 3.3.12  

**Arduino IDE settings**

- Board: ESP32C3 Dev Module
- ESP CDC On Boot: Disabled
- CPU Frequency: 80MHz (WiFi)
- Core Debug Level: None
- Erase All Flash Before Sketch Upload: Disabled
- Flash frequency: 80Mhz
- Flash Mode: QIO
- Flash Size: 2MB (16Mb)
- JTAG Adapter: Disabled
- Partition Scheme: Minimal (1.3MB APP/700KB SPIFFS)
- Upload Speed: 921600
- Zigbee Mode: Disabled
- Programmer: Esptool

**Build and upload**

Open `Intercom.ino` in the Arduino IDE, select the settings listed above and upload. The sketch has no dependencies beyond the ESP32 board core.

**Wiring (MAX98357A)**

| MAX98357A | ESP32-C3 |
|-----------|----------|
| VIN       | 5V       |
| GND       | GND      |
| DIN       | GPIO7    |
| BCLK      | GPIO6    |
| LRC       | GPIO10   |
| GAIN      | unconnected (9 dB) / GND (12 dB) / 100k to GND (15 dB) / Vin (6 dB) / 100k to Vin (3 dB) |
| SD        | unconnected -> (L+R)/2 |

Speaker is connected directly to the MAX98357A output terminals. The amplifier is bridge-tied, do not connect the output to ground.

On-board LEDs. Only RED and BLUE carry status information; GREEN, YELLOW and WHITE are driven low at boot and never light up:

| LED    | Pin     |
|--------|---------|
| RED    | GPIO3   |
| GREEN  | GPIO4   |
| BLUE   | GPIO5   |
| YELLOW | GPIO18  |
| WHITE  | GPIO19  |

LED behaviour:

- RED on - no saved Wi-Fi configuration (no connection, no startup beep).
- RED off, BLUE on - configuration saved, connecting or reconnecting.
- BLUE off - connected and ready.

There is no connection timeout: with a wrong SSID or password the BLUE LED stays on forever. Run `reset`, then `setup`, and check the credentials.

**Wi-Fi configuration (serial CLI)**

On first boot (no saved configuration) the red LED is on, the board does not connect to Wi-Fi and does not play the startup beep. Connect to UART0 at 115200 8N1 and use the CLI. The CLI is available at any time, also when the board is already connected:

| Command | Action |
|---------|--------|
| `setup` | Prompt for SSID and password, save them to NVS, reboot |
| `reset` | Erase the Wi-Fi configuration, reboot |
| `ip`    | Print the current IP and MAC address (when connected) |

Requirements and notes:

- Commands are case-insensitive.
- Lines are terminated by LF (`\n`); CRLF works too, because trailing whitespace (including `\r`) is trimmed. Do not use CR-only line endings: such a line is processed only after the 3-second read timeout.
- The 3-second serial timeout applies to every character. If you pause for more than 3 seconds in the middle of the SSID or the password, what has been typed so far is accepted as the complete value and saved. Type the line and press Enter without long pauses.
- SSID and password are trimmed, so leading and trailing spaces cannot be used. An empty password (open network) is not supported.
- The SSID and password are stored in NVS (namespace `wifi`).

Run `setup` and enter the network name and password; the board saves them and reboots. Use `ip` to find the address to put into HomeBridge. After connecting, the device also advertises itself on the network via mDNS as `intercom.local`.

The address must not change: reserve the DHCP lease for the board's MAC address (printed by `ip`), otherwise HomeBridge keeps sending audio to the old address after the lease is renewed.

**HomeBridge configuration**

The ESP32 is the playback endpoint of the two-way audio. HomeBridge must be told to send the return audio to it. This is done with the `returnAudioTarget` option of the `homebridge-camera-ui` platform.

1. Open `config.json` (Homebridge UI -> Config).
2. Find the `homebridge-camera-ui` platform, then the camera that is bound to the doorbell (for example `Прихожая`).
3. Inside that camera's `videoConfig`, add the `returnAudioTarget` option:

```json
"returnAudioTarget": "-acodec pcm_s16le -ar 16000 -ac 2 -f s16le udp://192.168.1.154:5004"
```

Replace `192.168.1.154` with the IP address of the ESP32 (see the `ip` command).

A full `videoConfig` example (**Note: the IPs and video stream can be different in your configuration**):

```json
"videoConfig": {
    "source": "-i rtsp://admin:@192.168.1.100:8001/0/av0",
    "subSource": "-i rtsp://admin:@192.168.1.100:8001/0/av1",
    "stillImageSource": "-i rtsp://admin:@192.168.1.100:8001/0/av1",
    "vcodec": "copy",
    "acodec": "libfdk_aac",
    "audio": true,
    "returnAudioTarget": "-acodec pcm_s16le -ar 16000 -ac 2 -f s16le udp://192.168.1.154:5004"
}
```

4. Restart HomeBridge.

Important: `-ac 2` (stereo) and `-ar 16000` are required. The firmware decodes 16-bit 16 kHz frames and expects a stereo stream; the MAX98357A mixes both channels with `(L+R)/2`. With another sample rate the sound is played too fast or too slow; a mono stream is played at double speed.

**Volume**

The firmware has no software volume control: the stream is played at full scale, the level is set by the amplifier gain and by the stream itself.

If the intercom is too quiet, in order of preference:

- Raise the MAX98357A gain (see the GAIN wiring above).
- Power the amplifier from 5V (not 3.3V).
- Use a better speaker with higher sensitivity.
- Add a gain filter to `returnAudioTarget` (before `-f s16le`), for example `-af volume=6dB`.

**How the audio path works**

- Every UDP datagram is copied into a 16 KB ring buffer, which holds about 256 ms of 16 kHz stereo audio.
- A dedicated FreeRTOS task takes the data from the ring buffer and writes it to the I2S DMA buffers (8 buffers of 256 frames, about 128 ms in total).
- `tx_desc_auto_clear` is enabled, so an empty DMA buffer plays silence instead of repeating the last samples.
- When the ring buffer is full, the incoming datagram is dropped. There is no clock drift compensation, so a long continuous stream can drift and cause an occasional click.
- The firmware adds about 130 ms of DMA buffering plus up to 256 ms of ring buffering to the HomeBridge/ffmpeg delay.

**Limitations**

- Playback only: the firmware has no microphone, no doorbell button and no HomeKit pairing. The camera and HomeKit side is handled by HomeBridge.
- The audio stream is not authenticated: HomeBridge's `returnAudioTarget` cannot add authentication, so use the device on a trusted LAN only.
- No OTA update: the `Minimal` partition scheme has no OTA slots, so the firmware is updated over USB/UART. The sketch uses about 78% of the 1.3 MB application partition.
- The sketch uses the legacy I2S driver (`driver/i2s.h`). It builds with ESP32 Arduino core 3.3.12 (the header emits a deprecation warning that is hidden by the default warning level); the legacy driver is removed in ESP-IDF 6, so a future core upgrade will require the new `driver/i2s_std.h` API.

**Troubleshooting**

- `ip` reports `Wi-Fi is not connected`: the board is not connected, check `setup` and the credentials (the BLUE LED stays on).
- No sound: verify the `returnAudioTarget` IP address and port, and check that `ip` reports the same address (a renewed DHCP lease changes it).
- Distorted, fast or slow sound: the stream format does not match. Make sure `-ac 2` and `-ar 16000` are present in `returnAudioTarget`.
- Occasional clicks during playback: expected, the 256 ms jitter buffer drops a datagram when it overflows; heavy Wi-Fi load makes it more likely.
- Terminal does not react: terminate lines with LF (`\n`); CRLF also works, a CR-only line is processed only after the 3-second timeout.
- Cannot reconfigure the board after installation: there is no button and no access-point fallback, connect UART0 (115200 8N1) and run `reset`, then `setup`.
