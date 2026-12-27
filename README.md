# KpqC Embedded Benchmarks

**English** · [한국어](README.ko.md)

Two standalone Arduino sketches measure how long **HAETAE-3** and **SMAUG-T3** operations take on an ESP32-S3 and how much memory the firmware uses. Each sketch runs 1,000 iterations by default and checks the result of each round trip before reporting timings.

| Sketch | Timed operations | Functional check | Loop task stack |
| --- | --- | --- | ---: |
| [HAETAE-3](HAETAE-3/HAETAE-3.ino) | Key generation, signing, verification | Verify a signature on a fresh 32-byte message | 32 KiB |
| [SMAUG-T3](SMAUG-T3/SMAUG-T3.ino) · PKE | Key generation, encryption, decryption | Recover the original message | 24 KiB |
| [SMAUG-T3](SMAUG-T3/SMAUG-T3.ino) · KEM | Key generation, encapsulation, decapsulation | Match both shared secrets | Same task |

The SMAUG-T3 sketch runs the public-key encryption (PKE) and key encapsulation mechanism (KEM) tests in each iteration. It also checks packing and unpacking once before timing begins.

## Run on an ESP32-S3

Each sketch includes its own C sources in `src/`. Keep each folder intact. You can build either sketch without installing a separate cryptographic library.

1. Install **esp32 by Espressif Systems 3.3.5** with the Arduino Boards Manager. If needed, add the [Espressif package index](https://espressif.github.io/arduino-esp32/package_esp32_index.json) in Preferences.
2. Select **ESP32S3 Dev Module** and the port for your board. Choose the flash and USB settings that match your hardware.
3. Open `HAETAE-3/HAETAE-3.ino` or `SMAUG-T3/SMAUG-T3.ino`. Upload one sketch at a time.
4. Open the serial monitor at **115200 baud** and reset the board. Each reset starts a single run.

### Build with Arduino CLI

Run from the repository root. The first two commands are only needed to set up the platform.

```sh
arduino-cli core update-index --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core install esp32:esp32@3.3.5 --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli compile --fqbn esp32:esp32:esp32s3 HAETAE-3
arduino-cli compile --fqbn esp32:esp32:esp32s3 SMAUG-T3
```

## Build footprint

Both sketches compiled with Arduino CLI 1.3.1, Arduino-ESP32 3.3.5 and the default `esp32:esp32:esp32s3` board settings.

| Sketch | Program storage | Global and static RAM | RAM remaining at link time |
| --- | ---: | ---: | ---: |
| HAETAE-3 | 313,715 B | 267,024 B (81%) | 60,656 B |
| SMAUG-T3 | 300,419 B | 75,776 B (23%) | 251,904 B |

**HAETAE-3 triggered a low-memory warning.** The remaining space must also accommodate runtime allocations and the task stack. Check for resets and inspect the minimum free heap and stack high-water mark on your board. These figures come from the build tools. No on-device run was performed for this release.

## Read a run

Confirm the startup banner shows `HAETAE mode = 3` or `CRYPTO_ALGNAME: smaugt_mode3`. The default run should finish with `PASS: 1000 iterations completed.` A failed functional check stops the run before the statistics are printed. Discard interrupted runs and runs with watchdog errors.

| Serial field | How to interpret it |
| --- | --- |
| Average | Arithmetic mean of the per-operation samples. Each call is bracketed by `millis()` and `ESP.getCycleCount()`. |
| Upper median | Each metric is sorted separately. For 1,000 observations the sketch prints the 501st value. |
| BSS and Data | Static sections of the entire firmware, including the arrays used to record samples. |
| Current / minimum free heap | Available heap at the end of the run and its low point since startup. |
| Stack high-water mark | Smallest observed amount of unused stack in the running task. |

Milliseconds have coarse resolution for short calls. For comparisons, record the CPU frequency, board, core version, build settings and sample count alongside the serial log. The memory report covers the Arduino runtime and benchmark harness as well as the algorithm. At 1,000 iterations, the timing arrays alone occupy 24,000 bytes for HAETAE and 48,000 bytes for SMAUG-T.

## Implementation notes

- **ESP32 port.** The sketches use `esp_random()` for test inputs, allocate the loop task stack explicitly, and service the task watchdog. The HAETAE port uses static working buffers and yields periodically during signing. Run one benchmark in a single task.
- **Configuration.** Parameter sets are selected in [HAETAE config.h](HAETAE-3/src/config.h) and [SMAUG-T config.h](SMAUG-T3/src/config.h). To change the sample count, edit `Iterations` or `ITERATION` in the corresponding sketch and rebuild. Use a positive value. Sample storage grows linearly.
- **Scope.** These are research benchmarks for functional checks and on-device measurements. A successful build alone gives no hardware timings. No measured mode-3 results are bundled.

## Credits

The cryptographic implementations come from Team HAETAE and Team SMAUG-T. This repository packages their C code with ESP32-specific adaptations, Arduino test harnesses, timing and memory reports. See [third-party notices](THIRD_PARTY_NOTICES.md) for source versions, credits and license texts.
