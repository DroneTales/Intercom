# Audio Intercom for Apple Home

![License: MIT](https://img.shields.io/badge/license-MIT-blue)
![Platform: ESP32-C3](https://img.shields.io/badge/platform-ESP32--C3-informational)
![Amplifier: MAX98357A](https://img.shields.io/badge/amplifier-MAX98357A-informational)
![HomeBridge: camera-ui](https://img.shields.io/badge/HomeBridge-camera--ui-success)

The intercom is the other half of the doorbell. You talk into your iPhone in the Home app, HomeBridge sends your voice over the home network, and the ESP32 plays it through a small speaker by the door — so you can answer without opening it.

This repository contains the firmware for the playback side of that conversation. The camera and the HomeKit side are handled by HomeBridge; the device receives the return audio stream over UDP and plays it through a MAX98357A amplifier. There is no cloud service, no account and no subscription. Questions are welcome in my [Telegram channel](https://t.me/drone_tales).

<img width="1280" height="640" alt="Audio Intercom for Apple Home" src=".github/social-preview.png" />

## Features

- Two-way audio in Apple Home through HomeBridge CameraUI.
- Voice from the iPhone comes out of a small speaker by the door.
- Wi-Fi credentials are entered once from a serial terminal and saved on the board.
- The device reconnects to Wi-Fi after a router restart.
- No cloud services, no account, no subscription.
- Open source under the MIT license.

## Components used

You can use **any** ESP32 for this project; the build below uses an ESP32C3-12F board with 2 MB of flash and onboard RGB, yellow and white LEDs. The firmware itself is not tied to the C3, but the pin map and Arduino IDE settings are for this board, so **check the LED and I2S pins if you use a different one**.

- ESP32C3-12F (or any other ESP32) board - 1 pc.
- MAX98357A I2S DAC/amplifier - 1 pc.
- Speaker, 4-8 Ohm, 2-3 W - 1 pc.
- 5V 1A power supply - 1 pc.

## Wiring (MAX98357A)

| MAX98357A | ESP32-C3 |
|-----------|----------|
| VIN       | 5V       |
| GND       | GND      |
| DIN       | GPIO7    |
| BCLK      | GPIO6    |
| LRC       | GPIO10   |
| GAIN      | unconnected (9 dB) / GND (12 dB) / 100k to GND (15 dB) / Vin (6 dB) / 100k to Vin (3 dB) |
| SD        | unconnected -> (L+R)/2 |

The speaker is connected directly to the MAX98357A output terminals. The amplifier is bridge-tied: do not connect the output to ground.

On-board LEDs. Only RED and BLUE carry status information; GREEN, YELLOW and WHITE are driven low at boot and never light up:

| LED    | Pin     |
|--------|---------|
| RED    | GPIO3   |
| GREEN  | GPIO4   |
| BLUE   | GPIO5   |
| YELLOW | GPIO18  |
| WHITE  | GPIO19  |

LED behaviour:

- RED on - no saved Wi-Fi configuration (the board does not connect and does not play the startup beep).
- RED off, BLUE on - configuration saved, connecting or reconnecting.
- BLUE off - connected and ready.

There is no connection timeout: with a wrong SSID or password the BLUE LED stays on. Run `reset`, then `setup`, and check the credentials.

## Firmware

### Arduino libraries used

- esp32 by Espressif Systems (board) - the sketch builds with core 3.3.12

### Arduino IDE settings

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

Open `Intercom.ino` in the Arduino IDE, select the settings above and upload. The sketch has no dependencies beyond the ESP32 board core.

## Wi-Fi configuration (serial CLI)

On the first boot, with no saved configuration, the red LED is on: the board does not connect to Wi-Fi and does not play the startup beep. Connect to UART0 at 115200 8N1 and use the CLI. The CLI is available at any time, also when the board is already connected.

| Command | Action |
|---------|--------|
| `setup` | Prompt for SSID and password, save them to NVS, reboot |
| `reset` | Erase the Wi-Fi configuration, reboot |
| `ip`    | Print the current IP and MAC address (when connected) |

Notes:

- Commands are case-insensitive.
- Use the default Newline (LF) setting in the Arduino IDE Serial Monitor; the firmware trims trailing spaces and `\r`, so CRLF also works.
- The SSID and password are trimmed, so leading and trailing spaces cannot be used. An empty password (open network) is not supported.
- The SSID and password are stored in NVS (namespace `wifi`).

Run `setup`, enter the network name and password, and the board saves them and reboots. Use `ip` to find the address to put into HomeBridge. After connecting, the device advertises itself on the network via mDNS as `intercom.local`.

The address must not change: reserve the DHCP lease for the board's MAC address (printed by `ip`), otherwise HomeBridge keeps sending audio to the old address after the lease is renewed.

## HomeBridge configuration

This is what makes your voice come out of the speaker. HomeBridge CameraUI has a `returnAudioTarget` option for the return audio of a two-way camera; the firmware listens for that stream on UDP port 5004.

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

Important: both `-ac 2` (stereo) and `-ar 16000` are required. The firmware decodes 16-bit 16 kHz frames and expects a stereo stream; the MAX98357A mixes both channels with `(L+R)/2`. With another sample rate the sound is played too fast or too slow; a mono stream is played at double speed.

## Volume

The firmware has no software volume control: the stream is played at full scale, and the level is set by the amplifier gain and by the stream itself.

If the intercom is too quiet, in order of preference:

- Raise the MAX98357A gain (see the GAIN wiring above).
- Power the amplifier from 5V (not 3.3V).
- Use a better speaker with higher sensitivity.
- Add a gain filter to `returnAudioTarget` (before `-f s16le`), for example `-af volume=6dB`.

## How it works

HomeBridge runs ffmpeg to convert your voice into 16 kHz stereo PCM and sends it to the ESP32 over UDP. The firmware copies each datagram into a 16 KB ring buffer, which holds about 256 ms of audio. A dedicated FreeRTOS task feeds the I2S DMA buffers (8 buffers of 256 frames, about 128 ms in total), and the MAX98357A plays the result. `tx_desc_auto_clear` is enabled, so an empty DMA buffer plays silence instead of repeating the last samples.

When the ring buffer is full, the incoming datagram is dropped. There is no clock drift compensation, so a long continuous stream can drift and cause an occasional click. Wi-Fi power saving is disabled to keep the stream smooth. The firmware adds about 130 ms of DMA buffering plus up to 256 ms of ring buffering to the HomeBridge/ffmpeg delay.

## Notes and limitations

- Playback only: the firmware has no microphone, no doorbell button and no HomeKit pairing. The camera and HomeKit side is handled by HomeBridge.
- HomeBridge sends the audio over plain UDP and the stream is not authenticated; the intercom is meant for a trusted home network.
- No OTA update: the `Minimal` partition scheme has no OTA slots, so the firmware is updated over USB/UART. The sketch uses about 78% of the 1.3 MB application partition.
- The sketch uses the legacy I2S driver (`driver/i2s.h`). It builds with ESP32 Arduino core 3.3.12; the legacy driver is removed in ESP-IDF 6, so a future core upgrade will require the new `driver/i2s_std.h` API.

## Troubleshooting

- `ip` reports `Wi-Fi is not connected`: the board is not connected, check `setup` and the credentials (the BLUE LED stays on).
- No sound: verify the `returnAudioTarget` IP address and port, and check that `ip` reports the same address (a renewed DHCP lease changes it).
- Distorted, fast or slow sound: the stream format does not match. Make sure `-ac 2` and `-ar 16000` are present in `returnAudioTarget`.
- Occasional clicks during playback: expected, the 256 ms jitter buffer drops a datagram when it overflows; heavy Wi-Fi load makes it more likely.
- The terminal does not react: check that you are at 115200 8N1 and that lines end with LF (the default in the Arduino Serial Monitor).
- Cannot reconfigure the board after installation: there is no button and no access-point fallback, so connect UART0 (115200 8N1) and run `reset`, then `setup`.

## See also

- [VideoDoorbell](https://github.com/DroneTales/VideoDoorbell) - the doorbell and camera part of the setup.
- [HomeBridge CameraUI](https://github.com/seydx/homebridge-camera-ui) - the HomeBridge plugin that sends the return audio.

## License

This project is licensed under the MIT License. See [LICENSE](LICENSE).
