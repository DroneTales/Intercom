// ESP32C3 12F (C3-2M) Board
// =====================================================================================
// Arduino IDE settings:
//   - Board: ESP32C3 Dev Module
//   - ESP CDC On Boot: Disabled
//   - CPU Frequency: 80MHz (WiFi)
//   - Core Debug Level: None
//   - Erase All Flash Before Sketch Upload: Disabled
//   - Flash frequency: 80Mhz
//   - Flash Mode: QIO
//   - Flash Size: 2MB (16Mb)
//   - JTAG Adapter: Disabled
//   - Partition Scheme: Minimal (1.3MB APP/700KB SPIFFS)
//   - Upload Speed: 921600
//   - Zigbee Mode: Disabled
//   - Programmer: Esptool
// =====================================================================================
//
// Serial CLI (UART0):
//   setup - enter Wi-Fi SSID and password, save, reboot
//   reset - erase Wi-Fi configuration, reboot
//   ip    - print current IP and MAC address (when connected)
//
// MAX98357A wiring (I2S, 16-bit, 16 kHz, mono duplicated into stereo):
//   VIN  -> 5V
//   GND  -> GND
//   DIN  -> MAX_DIN_PIN
//   BCLK -> MAX_BCLK_PIN
//   LRC  -> MAX_LRC_PIN
//   SD   -> mono output (hardware-dependent; see MAX98357A SD_MODE table)
//   GAIN -> unconnected (9 dB)
//           GND (12 dB)
//           100k to GND (15 dB)
//           Vin (6 dB)
//           100k to Vin (3 dB)
//
// Note: ESP32-C3 has no built-in DAC (no GPIO25/26), so only the external MAX98357A
// is used.
//
// =====================================================================================


#include <driver/i2s.h>

#include <AsyncUDP.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <WiFi.h>


/**************************************************************************************/
/*                                  Pins  definition                                  */

// RGB LED pins.
#define RED_LED_PIN         GPIO_NUM_3
#define GREEN_LED_PIN       GPIO_NUM_4
#define BLUE_LED_PIN        GPIO_NUM_5
// Standalone LED pins.
#define YELLOW_LED_PIN      GPIO_NUM_18
#define WHITE_LED_PIN       GPIO_NUM_19

// MAX98357A pins.
#define MAX_BCLK_PIN        GPIO_NUM_6
#define MAX_DIN_PIN         GPIO_NUM_7
#define MAX_LRC_PIN         GPIO_NUM_10

/**************************************************************************************/


/**************************************************************************************/
/*                                      Constants                                     */

/*                                   I2S  constants                                   */

// Sample rate.
#define I2S_SAMPLE_RATE     16000
// DMA buffer length in samples.
#define I2S_BUFFER_LENGTH   256
// Number of DMA buffers.
#define I2S_BUFFER_COUNT    8

/*                                   Beep constants                                   */

#define INIT_BEEP_FREQ      440.0f
#define INIT_BEEP_DURATION  250

/*                               Ring buffer  constants                               */

#define RING_BUFFER_SIZE    16384

/*                                 Network  constants                                 */

#define HOST_NAME           "intercom"
#define UDP_PORT            5004

/**************************************************************************************/


/**************************************************************************************/
/*                                  Global variables                                  */

// Ring buffer handle.
RingbufHandle_t RingBuffer;
// UDP server.
AsyncUDP Server;
// Wi-Fi credentials storage.
Preferences Settings;

/**************************************************************************************/


/**************************************************************************************/
/*                             Wi-Fi  settings management                             */

// Loads Wi-Fi credentials from NVS. Returns false if not configured.
bool LoadSettings(String& Ssid, String& Password)
{
    Settings.begin("wifi", true);
    Ssid = Settings.getString("ssid", "");
    Password = Settings.getString("pass", "");
    Settings.end();
    return Ssid.length() > 0 && Password.length() > 0;
}

// Saves Wi-Fi credentials to NVS.
void SaveSettings(const String& Ssid, const String& Password)
{
    Settings.begin("wifi", false);
    Settings.putString("ssid", Ssid);
    Settings.putString("pass", Password);
    Settings.end();
}

// Erases Wi-Fi credentials from NVS.
void ResetSettings()
{
    Settings.begin("wifi", false);
    Settings.remove("ssid");
    Settings.remove("pass");
    Settings.end();
}

/**************************************************************************************/


/**************************************************************************************/
/*                                  Helper functions                                  */

// Plays simple beep sound (mono sample duplicated into stereo).
void Beep(const float Freq, const uint32_t Duration)
{
    const int32_t TotalSamples = (I2S_SAMPLE_RATE * Duration) / 1000;
    const float PhaseIncrement = 2.0f * PI * Freq / I2S_SAMPLE_RATE;

    int16_t Buffer[I2S_BUFFER_LENGTH * 2];
    float Phase = 0.0f;
    int32_t GeneratedSamples = 0;
    while (GeneratedSamples < TotalSamples)
    {
        int32_t SamplesToWrite = min((int32_t)I2S_BUFFER_LENGTH,
            TotalSamples - GeneratedSamples);
        for (int32_t i = 0; i < SamplesToWrite; i++)
        {
            int16_t Sample = (int16_t)(sinf(Phase) * 32767);
            Buffer[i * 2] = Sample;
            Buffer[i * 2 + 1] = Sample;
            
            Phase += PhaseIncrement;
            if (Phase >= 2.0f * PI)
                Phase -= 2.0f * PI;
        }
        
        size_t Written;
        i2s_write(I2S_NUM_0, Buffer, SamplesToWrite * sizeof(int16_t) * 2,
            &Written, portMAX_DELAY);

        GeneratedSamples += SamplesToWrite;
    }

    delay(20);
}

/**************************************************************************************/


/**************************************************************************************/
/*                                   Event handlers                                   */

// UDP server events handler.
void OnUDPPacket(AsyncUDPPacket& Packet)
{
    xRingbufferSend(RingBuffer, Packet.data(), Packet.length(), 0);
}

// Wi-Fi events handler.
void OnWiFiEvent(WiFiEvent_t Event)
{
    switch (Event)
    {
        case ARDUINO_EVENT_WIFI_STA_CONNECTED:
            break;
        
        case ARDUINO_EVENT_WIFI_STA_GOT_IP:
            // Turn the blue LED off indicating that we are ready to work.
            digitalWrite(BLUE_LED_PIN, LOW);
            // Start UDP server.
            Server.listen(UDP_PORT);
            // Start mDNS advertiser.
            MDNS.begin(HOST_NAME);
            break;
        
        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
            // Stop mDNS advertiser.
            MDNS.end();
            // Stop UDP server.
            Server.close();
            // Turn the blue LED on.
            digitalWrite(BLUE_LED_PIN, HIGH);
            // Start reconnection procedure.
            WiFi.reconnect();
            break;
    }
}

/**************************************************************************************/


/**************************************************************************************/
/*                              Audio playback functions                              */

// The main audio playback task.
void AudioTask(void* Arg)
{
    size_t ItemSize;
    while (true)
    {
        uint8_t* Data = (uint8_t*)xRingbufferReceive(RingBuffer, &ItemSize, portMAX_DELAY);
        if (Data != nullptr)
        {
            size_t Written = 0;
            i2s_write(I2S_NUM_0, Data, ItemSize, &Written, portMAX_DELAY);
            vRingbufferReturnItem(RingBuffer, (void*)Data);
        }
    }
}

/**************************************************************************************/


/**************************************************************************************/
/*                                     Serial CLI                                     */

// Reboots the board.
void Reboot()
{
    delay(50);
    Serial.flush();
    ESP.restart();
}

// Executes Reset command.
void ExecuteReset()
{
    ResetSettings();
    Serial.println("Wi-Fi configuration erased. Rebooting...");
    Reboot();
}

// Executes Setup command.
void ExecuteSetup()
{
    Serial.print("SSID: ");
    String Ssid = Serial.readStringUntil('\n');
    Ssid.trim();
    if (Ssid.length() == 0)
    {
        Serial.println("Error: SSID must not be empty.");
        return;
    }
    
    Serial.print("Password: ");
    String Password = Serial.readStringUntil('\n');
    Password.trim();
    if (Password.length() == 0)
    {
        Serial.println("Error: password must not be empty.");
        return;
    }
    
    SaveSettings(Ssid, Password);
    Serial.println("Wi-Fi configuration saved. Rebooting...");
    Reboot();
}

// Executes IP command.
void ExecuteIP()
{
    if (WiFi.status() != WL_CONNECTED)
    {
        Serial.println("Wi-Fi is not connected.");
        return;
    }
    
    Serial.print("IP:  ");
    Serial.println(WiFi.localIP());
    Serial.print("MAC: ");
    Serial.println(WiFi.macAddress());
}

// Handles a single CLI command line.
void HandleCommand(const String& Line)
{
    if (Line == "reset")
    {
        ExecuteReset();
        return;
    }
    
    if (Line == "setup")
    {
        ExecuteSetup();
        return;
    }
    
    if (Line == "ip")
    {
        ExecuteIP();
        return;
    }

    Serial.println("Unknown command. Available: setup, reset, ip");
}

/**************************************************************************************/


/**************************************************************************************/
/*                                 Arduino  functions                                 */

// Arduino initialization routine.
void setup()
{
    Serial.begin(115200);
    // Allow slow typing in SSID/password lines.
    Serial.setTimeout(3000);

    // Initialize RGB LED pins.
    pinMode(RED_LED_PIN, OUTPUT);
    pinMode(GREEN_LED_PIN, OUTPUT);
    pinMode(BLUE_LED_PIN, OUTPUT);
    // Turn the red LED on: no Wi-Fi configuration yet.
    digitalWrite(RED_LED_PIN, HIGH);
    digitalWrite(GREEN_LED_PIN, LOW);
    digitalWrite(BLUE_LED_PIN, LOW);

    // Initialize standalone LED pins.
    pinMode(YELLOW_LED_PIN, OUTPUT);
    pinMode(WHITE_LED_PIN, OUTPUT);
    // Turn the standalone LEDs off.
    digitalWrite(YELLOW_LED_PIN, LOW);
    digitalWrite(WHITE_LED_PIN, LOW);

    String Ssid;
    String Password;
    if (!LoadSettings(Ssid, Password))
    {
        // No configuration: stay in setup mode (red LED on, CLI active).
        Serial.println("No Wi-Fi configuration. Use 'setup' to configure, 'reset' to erase.");
        return;
    }
    
    // Configuration exists: red off, blue on until connected.
    digitalWrite(RED_LED_PIN, LOW);
    digitalWrite(BLUE_LED_PIN, HIGH);
    
    // Prepare I2S configuration structures.
    i2s_config_t I2SConfig =
    {
        .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
        .sample_rate = I2S_SAMPLE_RATE,
        .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
        .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
        .communication_format = I2S_COMM_FORMAT_STAND_I2S,
        .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
        .dma_buf_count = I2S_BUFFER_COUNT,
        .dma_buf_len = I2S_BUFFER_LENGTH,
        .use_apll = false,
        .tx_desc_auto_clear = true,
        .fixed_mclk = 0
    };
    // Install I2S driver. We assume that it is always success.
    // I have no idea why it could fail, so simply ignore any errors.
    i2s_driver_install(I2S_NUM_0, &I2SConfig, 0, NULL);
    
    // Prepare I2S pins configuration structure.
    i2s_pin_config_t PinConfig =
    {
        .bck_io_num = MAX_BCLK_PIN,
        .ws_io_num = MAX_LRC_PIN,
        .data_out_num = MAX_DIN_PIN,
        .data_in_num = I2S_PIN_NO_CHANGE
    };
    // Initialize I2S pins.
    i2s_set_pin(I2S_NUM_0, &PinConfig);
    
    // Clear I2S DMA buffer.
    i2s_zero_dma_buffer(I2S_NUM_0);
    
    // Create audio ring buffer.
    RingBuffer = xRingbufferCreate(RING_BUFFER_SIZE, RINGBUF_TYPE_BYTEBUF);
    
    // Before Wi-Fi initialization we need to initialize the UDP server/
    // It is very simple because we just assign the OnPacket event handler.
    // The server starts listening when Wi-Fi connects to a network.
    Server.onPacket(OnUDPPacket);
    
    // Initialize Wi-Fi subsystem.
    WiFi.onEvent(OnWiFiEvent);
    WiFi.mode(WIFI_STA);
    // isable sleep mode.
    WiFi.setSleep(false);
    WiFi.persistent(false);
    // Also disable auto reconnecte because we manage it manually.
    WiFi.setAutoReconnect(false);
    WiFi.begin(Ssid, Password);
    
    // Play beep to indicate initialization completed.
    Beep(INIT_BEEP_FREQ, INIT_BEEP_DURATION);
    
    // Start audio playback task now. We can not start it early because of Beep().
    xTaskCreate(AudioTask, "Audio", 4096, NULL, tskIDLE_PRIORITY + 2, NULL);
}

// Arduino main loop.
void loop()
{
    String Line = Serial.readStringUntil('\n');
    Line.trim();
    if (Line.length() == 0)
        return;
    Line.toLowerCase();
    HandleCommand(Line);
}

/**************************************************************************************/
