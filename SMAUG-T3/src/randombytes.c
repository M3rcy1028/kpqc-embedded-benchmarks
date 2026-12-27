// ESP32 구현만 존재
#include "randombytes.h"

int randombytes(uint8_t* out, size_t outlen) {
    while (outlen > 0) {
        uint32_t r = esp_random();
        size_t len = (outlen > 4) ? 4 : outlen;

        for (size_t i = 0; i < len; i++) {
            out[i] = (uint8_t)(r & 0xFF);
            r >>= 8;
        }

        out += len;
        outlen -= len;
    }

    return 0;
}
