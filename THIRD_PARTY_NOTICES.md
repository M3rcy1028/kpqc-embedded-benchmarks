# Third-party notices

The two sketches bundle separate C implementations. The source links identify the algorithm teams and their publications. Check the local configuration headers for the parameter sets used by these sketches.

| Component | Source and scope | License notice |
| --- | --- | --- |
| [HAETAE-3 source](HAETAE-3/src/) | Team HAETAE, archived July 2024 reference implementation (`implem/ref`) with changes for ESP32. See the [project](https://www.kpqc.cryptolab.co.kr/haetae) and [current upstream](https://github.com/CryptoLabInc/HAETAE). | [Team HAETAE, 2023–2024](HAETAE-3/src/LICENSE) |
| [SMAUG-T3 source](SMAUG-T3/src/) | Team SMAUG-T, [SMAUG-T 1.1.1](https://github.com/CryptoLabInc/SMAUG-T) reference implementation with ESP32 configuration and randomness support. See also the [earlier release](https://github.com/hmchoe0528/SMAUG-T_public). | [Team SMAUG-T, 2026](SMAUG-T3/src/LICENSE) and [earlier notice, 2023](SMAUG-T3/src/LICENSE.legacy) |

The public-domain credits in [fips202.c](HAETAE-3/src/fips202.c) and [rans_byte.h](HAETAE-3/src/rans_byte.h) are preserved in the source files. The [Arduino-ESP32 platform](https://github.com/espressif/arduino-esp32/tree/3.3.5) is installed separately.

These notices apply to the corresponding upstream components. The repository does not assign a new license to the original benchmark sketches.
