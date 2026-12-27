#include "randombytes.h"

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "esp_system.h"   // esp_random()
#include "esp_random.h"
void randombytes_init(unsigned char *entropy_input,
                      unsigned char *personalization_string,
                      int security_strength) {
    (void)entropy_input;
    (void)personalization_string;
    (void)security_strength;
    // ESP32는 HW RNG(esp_random) 사용 -> init 필요 없음 (no-op)
}

int randombytes(uint8_t *out, size_t outlen) {
    if (!out && outlen) return RNG_BAD_OUTBUF;

    size_t i = 0;

    // 4바이트씩 채우기
    while (i + 4 <= outlen) {
        uint32_t r = esp_random();
        memcpy(out + i, &r, 4);
        i += 4;
    }

    // 남은 바이트
    if (i < outlen) {
        uint32_t r = esp_random();
        memcpy(out + i, &r, outlen - i);
    }

    return RNG_SUCCESS;
}

// 헤더에 선언이 남아있어서 링크 에러 방지용 더미 제공
// (ESP32 Arduino 버전에서는 사용하지 않음)
void AES256_CTR_DRBG_Update(unsigned char *provided_data,
                            unsigned char *Key,
                            unsigned char *V) {
    (void)provided_data;
    (void)Key;
    (void)V;
}
