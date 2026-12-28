# Nova V2

Nova is a voice assistant I built into a copper cage on my desk. It runs on a single ESP32-S3 with no PC or server in between: you say "Hey Nova", it wakes up, and you're talking to OpenAI's realtime voice model. You can cut it off mid-sentence, and it remembers you between conversations.

![V1 on the left, Nova V2 on the right](docs/nova-v1-v2.jpeg)

![Schematic](docs/schematic.jpg)

## How it started

Last summer I built V1 and called it Nora. It was a small copper cage with one mic, a tiny OLED and one speaker, but the ESP32 only shuttled audio back and forth. A Python script on my laptop did the actual talking to Gemini Live, so it was really a laptop accessory.

It taught me a few things the hard way. The OLED kept dying from noise, the amp supply hummed, the speaker crackled until I put resistors on the I2S lines, and a battery should never touch a bare metal frame. Nora sits on a shelf now with its battery out.

Nova V2 started as an upgrade and turned into a different project. The frame is 2 mm bare copper wire I bent by hand into a hexagon, and the whole frame is the circuit's ground. There's no PCB and no case: every part is soldered straight onto the copper.

## What it does

- Wakes up on "Hey Nova". The wake word runs on the chip, so no audio leaves the device before that. There are two engines: Espressif's WakeNet and a small model I trained myself, switchable from the web panel.
- Talks to OpenAI GPT-Live straight from the ESP32-S3, over WebRTC (Opus) or a plain WebSocket, depending on the build.
- Lets you interrupt. It removes its own voice from the mic signal in software, so it can hear you while it's talking.
- Remembers notes about you, even the ones it forgot to save while talking: after each conversation, a second model reads the transcript and decides what's worth keeping and what's out of date.
- Searches the web and sets timers and alarms by voice, and changes its own volume, brightness and settings.
- Checks the weather every hour and pulls a short news digest three times a day.
- Has its own UI on a 1.8" screen, a two-coloured liquid shape that moves with your voice and Nova's, and a web panel at nova.local for live logs, settings and wireless updates.

## How it works

```mermaid
flowchart LR
    MIC["2x INMP441 mics"] -->|asleep| WAKE["Hey Nova: WakeNet or own model"]
    MIC -->|awake| AEC["Echo canceller"]
    REF["Copy of what the speakers play"] --> AEC
    AEC -->|WebRTC or WebSocket| LIVE["OpenAI GPT-Live"]
    LIVE -->|voice| SPK["2x MAX98357A + speakers"]
    SPK --> REF
    LIVE <-->|delegation| BACK["Backend model: search + tools"]
    BACK --> MEM[("Flash: notes, timers")]
    LIVE -->|captions| TFT["1.8 inch screen"]
```

While Nova is asleep, only the wake word engine listens. After "Hey Nova" that engine is unloaded, a session with OpenAI opens, and the mic is streamed through the echo canceller. GPT-Live doesn't call tools itself: when you ask for a search or a timer, it hands the job to a backend model, which calls the functions the firmware exposes.

### Echo cancellation without a codec

Voice assistant boards usually have an audio codec that feeds the speaker signal back as a reference. Nova only has two I2S amps, so I build that reference myself. Everything Nova says is kept in a 4-second buffer, a calibration command plays white noise to find the speaker-to-mic delay (81.6 ms on this cage), and Espressif's AEC subtracts it from the mic.

A gate after the AEC only lets through sound that's clearly louder than the leftover echo. At 80% volume the leftover is usually 12–17 dB below the original, enough to talk over Nova at a normal voice.

### From Arduino IDE to ESP-IDF, and from WebSocket to WebRTC

Nova started as an Arduino IDE sketch streaming base64 PCM over a WebSocket. That worked, but I wanted talking to Nova to feel like the voice mode in the ChatGPT app, and WebRTC is the transport OpenAI built that for. So the build moved to ESP-IDF v5.5.5 with the Arduino core (3.3.12) as a component: the same sources, plus `firmware/nova_idf`.

The WebRTC build (`NOVA_RTC=1`) opens a session with an HTTP POST and an SDP offer, then runs ICE-lite, DTLS-SRTP and an `oai-events` data channel on Espressif's `esp_peer`. Audio is Opus both ways: 16 kHz up, 24 kHz down. The WebSocket build is still there as an alternative. In the ESP-IDF builds Wi-Fi, the API key and the panel password come from the board's NVS instead of `secrets.h`.

### A wake word of my own

Espressif's "Hey Nova" was trained on synthetic English voices and kept missing me. I trained a small streaming model with [microWakeWord](https://github.com/kahrendt/microWakeWord): about 900 English voices from Piper (LibriTTS-R) plus German, French and Dutch ones, some phoneme strings closer to how a Turkish speaker says it, and hard negatives like "hey nora", "supernova" and "casanova". It's 62 KB as an int8 TensorFlow Lite Micro model and runs on the S3 with the same feature front end the training used (pymicro-features, built as an ESP-IDF component). The first version learned only from synthetic voices and hardly ever heard me, so the current one is also trained on "Hey Nova"s recorded through Nova's own mic (the web panel captures them). On a desktop, streaming recordings it had never seen, it caught 20 out of 20 (the version before caught 1), with about 0.2 false wakes per hour over 15 hours of other people's speech. That is one voice in one room. The scripts are in `firmware/nova_tools/uyandirma_egitim`.

### Running out of RAM

TLS, the wake word engine and the AEC all need internal RAM, and early builds kept failing the TLS handshake with "Memory allocation failed". I moved every big buffer to PSRAM and made the wake word engine exist only while Nova sleeps. The firmware also sets two 17 KB blocks aside at boot, so there's always room for a TLS connection.

### The mics that kept dropping out

Both mics would cut out at random, mostly while I was typing, and the multimeter said everything was fine. I added a loopback test where the ESP32 feeds its own clock into the data pin; it passed every time, so it wasn't the firmware. A live monitor that lights the LED per mic did the rest: I wiggled the joints, the colour changed, and it was a cold solder joint. After resoldering, 600 checks came back clean.

### Picking the model

I tried three live voice models on the same board, behind the same interface, before settling on one. Nova now runs `gpt-live-1.2` (falling back to `gpt-live-1.1` if the server refuses it).

|  | Gemini 3.8 Live | GPT Realtime 2.1 | GPT-Live 1 |
| --- | --- | --- | --- |
| Time to first audio | ~1.0–1.2 s | ~1.2–3.5 s | ~0.8–1.5 s |
| Short Turkish phrases transcribed right | often wrong | often wrong | yes |
| Turn taking | waits for silence | semantic VAD | listens while it talks |

GPT-Live was the fastest, the only one that got short Turkish phrases right, and it can listen while it talks, which makes interrupting it feel natural.

## Hardware

| Part | Notes |
| --- | --- |
| ESP32-S3 N16R8 | 16 MB flash, 8 MB PSRAM |
| 2x INMP441 | I2S mics on one bus (one L/R pin to GND, the other to 3V3), hanging from the lower front corners |
| 2x MAX98357A | I2S amps, both playing the same mono signal; GAIN and SD left floating |
| 2x 5 cm 8 Ω 5 W speakers | One on each side of the cage |
| 1.8" ST7735 TFT | 160x128, SPI |
| 2x 18650 in parallel | TP4056 USB-C charger, MT3608 boost to 5 V |
| 47k/47k divider | Battery voltage on an ADC pin |

Battery negative never touches the cage; the cage joins ground at the boost converter's output. I scrape the copper clean before every joint, and the signal wires to the mics are thin enamelled wire.

| Function | GPIO |
| --- | --- |
| Right amp BCLK / LRC / DIN | 42 / 2 / 41 |
| Left amp BCLK / LRC / DIN | 10 / 11 / 9 |
| Mic SCK / WS / SD | 12 / 13 / 14 |
| TFT BLK / CS / DC / RST / MOSI / SCK | 4 / 5 / 6 / 7 / 15 / 16 |
| Battery ADC | 3 |
| BOOT button / RGB LED | 0 / 48 |

The schematic is hand-drawn and a little behind; `firmware/nova_live/config.h` is the source of truth.

## Building it

There are two ways to build the same sources.

### Arduino IDE (WebSocket)

Arduino IDE with the esp32 core 3.3.12 or newer. Board: ESP32S3 Dev Module, PSRAM: OPI PSRAM, Flash Size: 16MB, Partition Scheme: Custom, Flash Mode: QIO 80MHz. Libraries: Adafruit GFX and Adafruit ST7735 and ST7789 (ArduinoJson is already in the folder).

1. Copy `secrets.example.h` to `secrets.h` and fill in your Wi-Fi, OpenAI API key and an OTA password.
2. Give Nova a personality: copy `kisilik_ozel.example.h` to `kisilik_ozel.h` and write it there (`KISILIK` in `kisilik.h` is empty on purpose). If you want it to know you, copy `kisisel.example.h` to `kisisel.h`. For local weather, copy `yerel.example.h` to `yerel.h` and set your city. None of these files are committed.
3. Flash over USB the first time. After that you can update from nova.local or the IDE's network port.
4. Run `a` once over Serial to measure the echo delay, then `e` to turn interrupting on.

The screen is in English by default; set `UI_ENGLISH` to `0` in `config.h` for Turkish.

The Arduino IDE build only has Espressif's wake word engine; the custom model needs the ESP-IDF build.

### ESP-IDF (WebRTC or WebSocket)

Linux or WSL with ESP-IDF v5.5.5. `firmware/derleme_araclari/idf_nova/kur.sh` fetches and patches the components once (Arduino core, ESP-SR, esp_peer, TFLite Micro and a few others), then:

```bash
cd firmware/nova_idf
NOVA_BILESEN=<components folder> NOVA_RTC=1 ./derle.sh   # WebRTC: nova_<version>_idf_rtc.bin
NOVA_BILESEN=<components folder> ./derle.sh              # WebSocket: nova_<version>_idf.bin
```

The .bin goes on the board from the web panel's update button. These builds read Wi-Fi, the API key and the panel password from NVS, which an Arduino IDE build (2.9.17 or later) writes on first boot, so flash that once first. More in `firmware/nova_idf/OKU.md` (Turkish).

## Tests

The conversation logic, tools, memory, echo math and screen renderer also build on Linux and run against a fake GPT-Live server:

```bash
cd firmware/tests/nova_live_masaustu
bash build.sh ../../nova_live
./t_wake && ./t_arac && ./t_echo && ./t_ekran
```

Each should end with `SONUC: GECTI` ("passed"). With the ESP-IDF components set up (`NOVA_BILESEN`), `build.sh` also builds `t_mww`, which runs the custom wake word engine on the WAV files in `test_ses/`.

## Known limits

- GPT-Live is billed per connected minute (about $0.05), silence included, so sessions close on their own after a short silence.
- When you interrupt, Nova stops after the server has transcribed you or after about 0.8 s of clear speech, so there's a short delay.
- Espressif's wake word model was trained on synthetic voices and works if you say it clearly. Mine is also trained on my own recordings, so it may miss other voices until you retrain it, and it hasn't had much time on the device yet.
- On the WebRTC build the echo canceller removes less of Nova's voice above about 1 kHz than on the WebSocket build, so the model sometimes hears pieces of its own reply. I'm still measuring why.
- Very loud playback pushes the speakers out of their linear range and the echo cancellation gets worse.
- Comments and logs are in Turkish.

## Credits and license

Thanks to [Espressif ESP-SR](https://github.com/espressif/esp-sr) for WakeNet, the AEC and the "Hey Nova" model, [esp-webrtc-solution](https://github.com/espressif/esp-webrtc-solution) for `esp_peer`, [microWakeWord](https://github.com/kahrendt/microWakeWord), [pymicro-features](https://github.com/rhasspy/pymicro-features), [esp-tflite-micro](https://github.com/espressif/esp-tflite-micro) and [Piper](https://github.com/rhasspy/piper) for the custom wake word, and to [RIO](https://github.com/mk14ray/RIO-XIAO-ESP32-S3-Gemini-Live-Voice-Assistant), which showed me codec-less echo cancellation on an ESP32-S3 was doable. Also Adafruit GFX and ST7735, ArduinoJson, the Instrument Sans font (OFL) and Open-Meteo.

MIT licensed; third-party parts keep their own licenses.
