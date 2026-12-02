# Two-Way Audio Intercom for Apple Home

Here you will find the firmware for a two-way audio intercom compatible with Apple Home. The device receives the return audio stream (your voice from the iPhone) from HomeBridge over UDP and plays it through a MAX98357A amplifier. If you have any questions, feel free to ask them in my [Telegram channel](t.me/drone_tales).

**Components used**

- ESP32C3 12F (C3-2M) board - 1 pc.
- MAX98357A I2S DAC/amplifier - 1 pc.
- Speaker, 4-8 Ohm, 2-3 W - 1 pc.
- 5V 1A power supply - 1 pc.
- Status LEDs (optional)

**Arduino libraries used**

- esp32 by Espressif Systems (board)
- AsyncUDP, ESPmDNS, Preferences (bundled with the ESP32 Arduino core, nothing to install)

**Arduino IDE settings**

- Board: ESP32C3 Dev Module
- ESP CDC On Boot: Disabled (Serial = UART0, used for the CLI)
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

**How it works**

```
Apple Home (talk button)
        |
        v
HomeKit return audio
        |
        v
HomeBridge (homebridge-camera-ui)
        |
        v
FFmpeg (returnAudioTarget)
        |
        v  UDP, s16le, 16 kHz, stereo
ESP32-C3  ->  I2S  ->  MAX98357A  ->  speaker
```

The ESP32 buffers incoming UDP packets and writes them to I2S. FFmpeg upmixes the mono voice into both stereo channels (`-ac 2`), so the MAX98357A in `(L+R)/2` mode outputs the full signal level.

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

Status LEDs (optional, only RED and BLUE are used by the firmware):

| LED    | Pin     |
|--------|---------|
| RED    | GPIO3   |
| GREEN  | GPIO4   |
| BLUE   | GPIO5   |
| YELLOW | GPIO18  |
| WHITE  | GPIO19  |

LED behaviour: red on means "no Wi-Fi configuration"; red off and blue on means "configured, connecting"; blue off means "connected and ready".

**Wi-Fi configuration (serial CLI)**

On first boot (no saved configuration) the red LED is on, the board does not connect to Wi-Fi and does not play the startup beep. Connect to UART0 at 115200 8N1 and use the CLI:

| Command | Action |
|---------|--------|
| `setup` | Prompt for SSID and password, save them to NVS, reboot |
| `reset` | Erase the Wi-Fi configuration, reboot |
| `ip`    | Print the current IP and MAC address (when connected) |

Requirements and notes:

- Commands are case-insensitive.
- The terminal must end every line with LF (`\n`). Do not use CR-only line endings.
- The SSID and password are stored in NVS (namespace `wifi`).

Run `setup` and enter the network name and password; the board saves them and reboots. Use `ip` to find the address to put into HomeBridge. After connecting, the device also advertises itself on the network via mDNS as `intercom.local`.

**HomeBridge configuration**

The ESP32 is the playback endpoint of the two-way audio. HomeBridge must be told to send the return audio to it. This is done with the `returnAudioTarget` option of the `homebridge-camera-ui` platform.

1. Open `config.json` (Homebridge UI -> Config).
2. Find the `homebridge-camera-ui` platform, then the camera that is bound to the doorbell (for example `Прихожая`).
3. Inside that camera's `videoConfig`, add the `returnAudioTarget` option:

```json
"returnAudioTarget": "-acodec pcm_s16le -ar 16000 -ac 2 -f s16le udp://192.168.1.154:5004"
```

Replace `192.168.1.154` with the IP address of the ESP32 (see the `ip` command).

A full `videoConfig` example:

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

Important: `-ac 2` (stereo) is required. The firmware expects a stereo stream and plays both channels; the MAX98357A mixes them with `(L+R)/2`.

**Volume**

If the intercom is too quiet, in order of preference:

- Raise the MAX98357A gain (see the GAIN wiring above).
- Power the amplifier from 5V (not 3.3V).
- Use a better speaker with higher sensitivity.
- Add a gain filter to `returnAudioTarget` (before `-f s16le`), for example `-af volume=6dB`.

**Troubleshooting**

- No `ip` output: the board is not connected, check `setup` and the credentials.
- No sound: verify `returnAudioTarget` IP/port, check that `ip` reports the same address.
- Distorted or fast sound: the stream is not stereo. Make sure `-ac 2` is present in `returnAudioTarget`.
- Terminal does not react: make sure lines end with LF (`\n`), not CR.
