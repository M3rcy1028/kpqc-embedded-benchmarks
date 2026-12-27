#include <Arduino.h>
SET_LOOP_TASK_STACK_SIZE(32 * 1024);	// stack 크기 할당
#include <algorithm>
#include "esp_task_wdt.h"
#include "esp_heap_caps.h" // Heap 상세 측정을 위해 필요

#include "src/decompose.h"
#include "src/fips202.h"
#include "src/packing.h"
#include "src/polyvec.h"
#include "src/randombytes.h"
#include "src/reduce.h"
#include "src/sign.h"

#include <string.h>   // memcpy

#define Iterations     (1000)
#define WDT_TIMEOUT_MS (10000)

uint8_t extended_flag = 0;

// 링커에서 제공하는 섹션 시작/끝 주소 심볼 (BSS 측정용)
extern char _bss_start;
extern char _bss_end;
extern char _data_start;
extern char _data_end;

// 통계 산출을 위한 데이터 저장용 배열
uint32_t kg_cycles[Iterations], kg_millis[Iterations];
uint32_t s_cycles[Iterations],  s_millis[Iterations];
uint32_t v_cycles[Iterations],  v_millis[Iterations];

int sign_verify_test(void);
int extended_test(void);
void print_stats(const char* label, uint32_t* cycles, uint32_t* times_ms);
void print_full_memory_report();

// --- TWDT 관리 로직 ---
static bool g_twdt_ok = false;
static bool g_twdt_disabled = false;

static void ensure_twdt_registered() {
  // 1) add 시도 (current task)
  esp_err_t err = esp_task_wdt_add(NULL);

  if (err == ESP_OK) {
    g_twdt_ok = true;
    return;
  }

  // 2) init 후 add 재시도 (init이 이미 되어있으면 ierr로 떨어질 수 있음)
  esp_task_wdt_config_t cfg = {
    .timeout_ms = WDT_TIMEOUT_MS,
    .idle_core_mask = 0,
    .trigger_panic = true
  };

  esp_err_t ierr = esp_task_wdt_init(&cfg);
  (void)ierr;

  esp_err_t aerr = esp_task_wdt_add(NULL);
  if (aerr == ESP_OK) {
    g_twdt_ok = true;
  } else {
    g_twdt_ok = false;
    // 등록 실패면 feeding 자체를 아예 안 하게
    g_twdt_disabled = true;
    Serial.printf("[TWDT] add failed: add_err=0x%x init_err=0x%x\n",
                  (unsigned)aerr, (unsigned)ierr);
  }
}

// --- [CHANGED] reset에서 에러가 나면 이후 WDT feed를 영구 중단하여 로그 제거 ---
static inline void feed_wdt_periodic(uint32_t i) {
  // TWDT가 실패/비활성화이면 아무 것도 안 함 (task not found 원천 차단)
  if (!g_twdt_ok || g_twdt_disabled) {
    if ((i & 0x3F) == 0) yield(); // 최소한 양보는 해줌
    return;
  }

  // reset 시도
  esp_err_t rerr = esp_task_wdt_reset();

  // reset이 실패하면(특히 task not found) → 이후 feeding 중단 (로그 도배 방지)
  if (rerr != ESP_OK) {
    g_twdt_disabled = true;

    // 딱 1번만 출력
    Serial.printf("[TWDT] reset failed (disable feeding). err=0x%x\n",
                  (unsigned)rerr);
    return;
  }
   // 너무 자주 yield하면 느려지니 적당히
   if ((i & 0x3F) == 0) {
     yield();
   }
}

uint32_t i = 0;
void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("====================================");
  Serial.println("HAETAE Signature Test on ESP32");
  Serial.println("====================================");
  Serial.printf("HAETAE mode = %d\n", HAETAE_MODE);
  Serial.printf("Running %d iterations...\n", Iterations);

  ensure_twdt_registered();

  unsigned last_step = 0;

  for (;i < Iterations; ++i) {
    feed_wdt_periodic(i);

    if (sign_verify_test()) {
      Serial.printf("FAIL: HAETAE at index %u\n", (unsigned)i);
      return;
    }

    if (extended_flag && extended_test()) {
      Serial.printf("FAIL: extended check at index %u\n", (unsigned)i);
      return;
    }

    const unsigned step = (i + 1) * 10 / Iterations;
    if (step > last_step) {
      Serial.printf("...%u%%\n", step * 10);
      last_step = step;
    }
  }
  Serial.println();

  Serial.println("\n\nPerformance Results (ms):");
  Serial.println("---------------------------------------------------------");
  print_stats("Key Generation", kg_cycles, kg_millis);
  print_stats("Sign          ", s_cycles,  s_millis);
  print_stats("Verify        ", v_cycles,  v_millis);

  print_full_memory_report();
  Serial.printf("PASS: %u iterations completed.\n", (unsigned)i);
}

void loop() {
  delay(1000);
}

int sign_verify_test(void) {

  // 1. Key Generation
  static uint8_t pk[CRYPTO_PUBLICKEYBYTES] = {0};
  static uint8_t sk[CRYPTO_SECRETKEYBYTES] = {0};

  uint32_t start_ms = millis();
  uint32_t start_c = ESP.getCycleCount();
  int status = crypto_sign_keypair(pk, sk);
  kg_cycles[i] = ESP.getCycleCount() - start_c;
  kg_millis[i] = millis() - start_ms;
  if (status != 0) return 1;

  size_t siglen = 0;

  // 2. Signing
  static uint8_t sig[CRYPTO_BYTES] = {0};
  static uint8_t msg[SEEDBYTES] = {0};

  randombytes(msg, SEEDBYTES);

  start_ms = millis();
  start_c = ESP.getCycleCount();
  status = crypto_sign_signature(sig, &siglen, msg, SEEDBYTES, sk);
  s_cycles[i] = ESP.getCycleCount() - start_c;
  s_millis[i] = millis() - start_ms;
  if (status != 0) return 1;

  // 3. Verification
  start_ms = millis();
  start_c = ESP.getCycleCount();
  int res = crypto_sign_verify(sig, siglen, msg, SEEDBYTES, pk);
  v_cycles[i] = ESP.getCycleCount() - start_c;
  v_millis[i] = millis() - start_ms;

  if (res) {
    Serial.println(">> sign and verify test failed");
    return 1; //failed
  }
  return 0; // success
}

int extended_test(void) {
  uint8_t pk1[CRYPTO_PUBLICKEYBYTES] = {0};
  uint8_t sk1[CRYPTO_SECRETKEYBYTES] = {0};
  uint8_t pk2[CRYPTO_PUBLICKEYBYTES] = {0};
  uint8_t sk2[CRYPTO_SECRETKEYBYTES] = {0};

  crypto_sign_keypair(pk1, sk1);
  crypto_sign_keypair(pk2, sk2);

  size_t siglen1 = 0;
  uint8_t sig1[CRYPTO_BYTES] = {0};
  uint8_t msg1[SEEDBYTES] = {0};

  uint8_t sig2[CRYPTO_BYTES] = {0};
  uint8_t msg2[SEEDBYTES] = {0};

  randombytes(msg1, SEEDBYTES);
  crypto_sign_signature(sig1, &siglen1, msg1, SEEDBYTES, sk1);

  if (!crypto_sign_verify(sig1, siglen1, msg1, SEEDBYTES, pk2)) {
    Serial.println("False positive: key missmatch");
    return 1;
  }

  randombytes(msg2, SEEDBYTES);

  if (!crypto_sign_verify(sig1, siglen1, msg2, SEEDBYTES, pk1)) {
    Serial.println("False positive: msg missmatch");
    return 1;
  }

  uint8_t randb[2];
  uint16_t r_index = 0xFFFF;
  uint8_t r_bit = 1;

  while (r_index >= CRYPTO_BYTES) {
    randombytes(randb, 2);
    r_index = (((uint16_t)randb[1]) << 4) ^ (uint16_t)randb[0];
  }
  r_bit = 1 << (randb[1] & 0b111);

  memcpy(sig2, sig1, siglen1);
  sig2[r_index] ^= r_bit;

  if (!crypto_sign_verify(sig2, siglen1, msg1, SEEDBYTES, pk1)) {
    Serial.printf("False positive: sig tampering: index = %u, bit = %u\n", r_index, r_bit);
    return 1;
  }

  return 0;
}

// --- 결과 출력 함수 (평균 및 Median 계산) ---
void print_stats(const char* label, uint32_t* cycles, uint32_t* times_ms) {
  // Median을 위한 정렬
  std::sort(cycles, cycles + Iterations);
  std::sort(times_ms, times_ms + Iterations);

  double total_c = 0, total_m = 0;
  for(int j=0; j<Iterations; j++) {
    total_c += cycles[j];
    total_m += times_ms[j];
  }

  Serial.printf("[%s]\n", label);
  Serial.printf("  - Average: %10.2f ms | %12.1f cycles\n", total_m/Iterations, total_c/Iterations);
  Serial.printf("  - Upper median: %10u ms | %12u cycles\n", times_ms[Iterations/2], cycles[Iterations/2]);
  Serial.println("---------------------------------------------------------");
}

void print_full_memory_report() {
    Serial.println("\n[ Memory Usage Report ]");
    Serial.println("---------------------------------------------------------");

    // 1. Static Memory (BSS + Data)
    // 컴파일 시 결정되는 전역/정적 변수 크기입니다.
    uint32_t bss_size = &_bss_end - &_bss_start;
    uint32_t data_size = &_data_end - &_data_start;
    Serial.printf("Static Memory (BSS) : %u bytes\n", bss_size);
    Serial.printf("Static Memory (Data): %u bytes\n", data_size);
    Serial.printf("Total Global/Static : %u bytes\n", bss_size + data_size);

    // 2. Heap Memory
    // 동적으로 남은 공간과 가장 적게 남았던 순간(Watermark)을 확인합니다.
    uint32_t free_heap = esp_get_free_heap_size();
    uint32_t min_free_heap = esp_get_minimum_free_heap_size();
    Serial.printf("Current Free Heap   : %u bytes\n", free_heap);
    Serial.printf("Minimum Free Heap   : %u bytes\n", min_free_heap);

    // 3. Stack Memory (Current Task)
    UBaseType_t stack_high_water_mark = uxTaskGetStackHighWaterMark(NULL);
    Serial.printf("Stack High WaterMark: %u bytes (Remaining)\n", (unsigned)(stack_high_water_mark * sizeof(StackType_t)));
    Serial.println("---------------------------------------------------------");
}
