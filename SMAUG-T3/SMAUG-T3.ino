extern "C" {
  #include "src/api.h"
  #include "src/indcpa.h"
  #include "src/pack.h"
  #include "src/params.h"
  #include "src/poly.h"
  #include "src/randombytes.h"
}

#include <Arduino.h>
SET_LOOP_TASK_STACK_SIZE(24 * 1024);

#include <algorithm>
#include <string.h>
#include "esp_task_wdt.h"
#include "esp_heap_caps.h"

#define ITERATION 1000
#define WDT_TIMEOUT_MS 10000

// Linker Symbol (For Memory evaluation)
extern char _bss_start;
extern char _bss_end;
extern char _data_start;
extern char _data_end;

// ------------------------
// Evaluation array
// ------------------------
uint32_t indcpa_kg_cycles[ITERATION], indcpa_kg_millis[ITERATION];
uint32_t indcpa_enc_cycles[ITERATION], indcpa_enc_millis[ITERATION];
uint32_t indcpa_dec_cycles[ITERATION], indcpa_dec_millis[ITERATION];

uint32_t kem_kg_cycles[ITERATION], kem_kg_millis[ITERATION];
uint32_t kem_enc_cycles[ITERATION], kem_enc_millis[ITERATION];
uint32_t kem_dec_cycles[ITERATION], kem_dec_millis[ITERATION];

// iteration index
uint32_t g_iter = 0;

// ------------------------
// Declare Functions
// ------------------------
int indcpa_test();
int kem_test();
int packing_test();
int check_bytes(uint8_t *bytes1, uint8_t *bytes2, size_t len, const char *name);
int check_poly(poly *data1, poly *data2, const char *name);
void print_stats(const char* label, uint32_t* cycles, uint32_t* times_ms);
void print_full_memory_report();

// ------------------------
// TWDT Management Logic
// ------------------------
static bool g_twdt_ok = false;
static bool g_twdt_disabled = false;

static void ensure_twdt_registered() {
  esp_err_t err = esp_task_wdt_add(NULL);

  if (err == ESP_OK) {
    g_twdt_ok = true;
    return;
  }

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
    g_twdt_disabled = true;
    Serial.printf("[TWDT] add failed: add_err=0x%x init_err=0x%x\n",
                  (unsigned)aerr, (unsigned)ierr);
  }
}

static inline void feed_wdt_periodic(uint32_t i) {
  if (!g_twdt_ok || g_twdt_disabled) {
    if ((i & 0x3F) == 0) yield();
    return;
  }

  esp_err_t rerr = esp_task_wdt_reset();

  if (rerr != ESP_OK) {
    g_twdt_disabled = true;
    Serial.printf("[TWDT] reset failed (disable feeding). err=0x%x\n",
                  (unsigned)rerr);
    return;
  }

  if ((i & 0x3F) == 0) {
    yield();
  }
}

// ------------------------
// Print Functions
// ------------------------
int check_bytes(uint8_t *bytes1, uint8_t *bytes2, size_t len, const char *name) {
  int fail = 0;
  for (size_t i = 0; i < len; i++) {
    if (bytes1[i] != bytes2[i]) {
      fail = 1;
      break;
    }
  }

  Serial.print(name);
  Serial.println(fail ? " fail" : " success");
  return fail;
}

int check_poly(poly *data1, poly *data2, const char *name) {
  int fail = 0;
  for (size_t i = 0; i < SMAUGT_N; i++) {
    if (data1->coeffs[i] != data2->coeffs[i]) {
      fail = 1;
      break;
    }
  }

  Serial.print(name);
  Serial.println(fail ? " fail" : " success");
  return fail;
}

// ------------------------
// setup / loop
// ------------------------
void setup() {
  Serial.begin(115200);
  delay(2000);

  Serial.println("====================================");
  Serial.println("SMAUGT KEM Test on Arduino");
  Serial.println("====================================");

  Serial.print("CRYPTO_ALGNAME: ");
  Serial.println(CRYPTO_ALGNAME);

  Serial.print("CRYPTO_SECRETKEYBYTES: ");
  Serial.println(CRYPTO_SECRETKEYBYTES);

  Serial.print("CRYPTO_PUBLICKEYBYTES: ");
  Serial.println(CRYPTO_PUBLICKEYBYTES);

  Serial.print("CRYPTO_CIPHERTEXTBYTES: ");
  Serial.println(CRYPTO_CIPHERTEXTBYTES);

  Serial.print("CRYPTO_BYTES: ");
  Serial.println(CRYPTO_BYTES);
  Serial.println();

  ensure_twdt_registered();

  if (packing_test()) {
    Serial.println("FAIL: packing_test");
    return;
  } else {
    Serial.println("packing_test success");
  }

  unsigned last_step = 0;
  for (g_iter = 0; g_iter < ITERATION; ++g_iter) {
    feed_wdt_periodic(g_iter);

    if (indcpa_test()) {
      Serial.printf("FAIL: PKE at index %u\n", (unsigned)g_iter);
      return;
    }

    if (kem_test()) {
      Serial.printf("FAIL: KEM at index %u\n", (unsigned)g_iter);
      return;
    }

    const unsigned step = (g_iter + 1) * 10 / ITERATION;
    if (step > last_step) {
      Serial.printf("...%u%%\n", step * 10);
      last_step = step;
    }
  }

  Serial.println();
  Serial.println("\n\nPerformance Results (ms):");
  Serial.println("---------------------------------------------------------");
  print_stats("INDCPA KeyGen ", indcpa_kg_cycles,  indcpa_kg_millis);
  print_stats("INDCPA Enc    ", indcpa_enc_cycles, indcpa_enc_millis);
  print_stats("INDCPA Dec    ", indcpa_dec_cycles, indcpa_dec_millis);
  print_stats("KEM KeyGen    ", kem_kg_cycles,     kem_kg_millis);
  print_stats("KEM Encaps    ", kem_enc_cycles,    kem_enc_millis);
  print_stats("KEM Decaps    ", kem_dec_cycles,    kem_dec_millis);

  print_full_memory_report();
  Serial.printf("PASS: %u iterations completed.\n", (unsigned)g_iter);
}

void loop() {
  delay(1000);
}

// ------------------------
// packing test
// ------------------------
int packing_test() {
  int fail = 0;
  static poly data1, data2;

  static uint8_t bytes1[SMAUGT_PKPOLY_BYTES];
  static uint8_t bytes2[SMAUGT_PKPOLY_BYTES];

  memset(bytes1, 0, sizeof(bytes1));
  memset(bytes2, 0, sizeof(bytes2));
  memset(&data1, 0, sizeof(poly));
  memset(&data2, 0, sizeof(poly));

  randombytes(bytes1, SMAUGT_PKPOLY_BYTES);
  memset(bytes1, 0, SMAUGT_PKPOLY_BYTES);

  pack_ring(bytes1, &data1);
  unpack_ring(&data2, bytes1);
  pack_ring(bytes2, &data2);

  Serial.print("SMAUGT_LOG_Q: ");
  Serial.println(SMAUGT_LOG_Q);
  fail += check_bytes(bytes1, bytes2, SMAUGT_PKPOLY_BYTES, "unpack_ring");
  fail += check_poly(&data1, &data2, "pack_ring");

  memset(bytes1, 0, sizeof(bytes1));
  memset(bytes2, 0, sizeof(bytes2));
  memset(&data1, 0, sizeof(poly));
  memset(&data2, 0, sizeof(poly));

  randombytes(bytes1, SMAUGT_CTPOLY1_BYTES);
  unpack_ring_p(&data1, bytes1);
  pack_ring_p(bytes1, &data1);

  unpack_ring_p(&data2, bytes1);
  pack_ring_p(bytes2, &data2);

  Serial.print("SMAUGT_LOG_P: ");
  Serial.println(SMAUGT_LOG_P);
  fail += check_bytes(bytes1, bytes2, SMAUGT_CTPOLY1_BYTES, "unpack_ring_p");
  fail += check_poly(&data1, &data2, "pack_ring_p");

  memset(bytes1, 0, sizeof(bytes1));
  memset(bytes2, 0, sizeof(bytes2));
  memset(&data1, 0, sizeof(poly));
  memset(&data2, 0, sizeof(poly));

  randombytes(bytes1, SMAUGT_CTPOLY2_BYTES);
  unpack_ring_p_prime(&data1, bytes1);
  pack_ring_p_prime(bytes1, &data1);

  unpack_ring_p_prime(&data2, bytes1);
  pack_ring_p_prime(bytes2, &data2);

  Serial.print("SMAUGT_LOG_P_PRIME: ");
  Serial.println(SMAUGT_LOG_P_PRIME);
  fail += check_bytes(bytes1, bytes2, SMAUGT_CTPOLY2_BYTES, "unpack_ring_p_prime");
  fail += check_poly(&data1, &data2, "pack_ring_p_prime");

  return fail;
}

// ------------------------
// IND-CPA test + 성능 측정
// ------------------------
int indcpa_test() {
  static uint8_t pk[SMAUGT_PUBLICKEY_BYTES] = {0};
  static uint8_t sk[SMAUGT_PKE_SECRETKEY_BYTES] = {0};
  static uint8_t ctxt[SMAUGT_CIPHERTEXT_BYTES] = {0};
  static uint8_t mu[SMAUGT_MSG_BYTES] = {0}, mu2[SMAUGT_MSG_BYTES] = {0};
  static uint8_t seed[SMAUGT_CRYPTO_BYTES] = {0};

  uint32_t start_ms, start_c;

  randombytes(seed, SMAUGT_CRYPTO_BYTES);

  // KeyGen
  start_ms = millis();
  start_c = ESP.getCycleCount();
  indcpa_keypair(pk, sk, seed);
  indcpa_kg_cycles[g_iter] = ESP.getCycleCount() - start_c;
  indcpa_kg_millis[g_iter] = millis() - start_ms;

  randombytes(mu, SMAUGT_MSG_BYTES);

  // Enc
  start_ms = millis();
  start_c = ESP.getCycleCount();
  indcpa_enc(ctxt, pk, mu, seed);
  indcpa_enc_cycles[g_iter] = ESP.getCycleCount() - start_c;
  indcpa_enc_millis[g_iter] = millis() - start_ms;

  // Dec
  start_ms = millis();
  start_c = ESP.getCycleCount();
  indcpa_dec(mu2, sk, ctxt);
  indcpa_dec_cycles[g_iter] = ESP.getCycleCount() - start_c;
  indcpa_dec_millis[g_iter] = millis() - start_ms;

  if (memcmp(mu, mu2, SMAUGT_MSG_BYTES) != 0) {
    Serial.println("indcpa_test fail");
    return 1;
  }

  return 0;
}

// ------------------------
// KEM test + 성능 측정
// ------------------------
int kem_test() {
  static uint8_t pk[SMAUGT_PUBLICKEY_BYTES] = {0};
  static uint8_t sk[SMAUGT_KEM_SECRETKEY_BYTES] = {0};
  static uint8_t ctxt[SMAUGT_CIPHERTEXT_BYTES] = {0};
  static uint8_t ss[SMAUGT_CRYPTO_BYTES] = {0}, ss2[SMAUGT_CRYPTO_BYTES] = {0};

  uint32_t start_ms, start_c;

  // KeyGen
  start_ms = millis();
  start_c = ESP.getCycleCount();
  int status = crypto_kem_keypair(pk, sk);
  kem_kg_cycles[g_iter] = ESP.getCycleCount() - start_c;
  kem_kg_millis[g_iter] = millis() - start_ms;
  if (status != 0) return 1;

  // Encaps
  start_ms = millis();
  start_c = ESP.getCycleCount();
  status = crypto_kem_enc(ctxt, ss, pk);
  kem_enc_cycles[g_iter] = ESP.getCycleCount() - start_c;
  kem_enc_millis[g_iter] = millis() - start_ms;
  if (status != 0) return 1;

  // Decaps
  start_ms = millis();
  start_c = ESP.getCycleCount();
  int res = crypto_kem_dec(ss2, ctxt, sk);
  kem_dec_cycles[g_iter] = ESP.getCycleCount() - start_c;
  kem_dec_millis[g_iter] = millis() - start_ms;

  if (memcmp(ss, ss2, SMAUGT_CRYPTO_BYTES) != 0) {
    Serial.println("kem_test fail");
    return 1;
  }

  return res;
}

// ------------------------
// 통계 출력
// ------------------------
void print_stats(const char* label, uint32_t* cycles, uint32_t* times_ms) {
  std::sort(cycles, cycles + ITERATION);
  std::sort(times_ms, times_ms + ITERATION);

  double total_c = 0, total_m = 0;
  for (int j = 0; j < ITERATION; j++) {
    total_c += cycles[j];
    total_m += times_ms[j];
  }

  Serial.printf("[%s]\n", label);
  Serial.printf("  - Average: %10.2f ms | %12.1f cycles\n", total_m / ITERATION, total_c / ITERATION);
  Serial.printf("  - Upper median: %10u ms | %12u cycles\n", times_ms[ITERATION / 2], cycles[ITERATION / 2]);
  Serial.println("---------------------------------------------------------");
}

// ------------------------
// 메모리 리포트
// ------------------------
void print_full_memory_report() {
  Serial.println("\n[ Memory Usage Report ]");
  Serial.println("---------------------------------------------------------");

  uint32_t bss_size = &_bss_end - &_bss_start;
  uint32_t data_size = &_data_end - &_data_start;
  Serial.printf("Static Memory (BSS) : %u bytes\n", bss_size);
  Serial.printf("Static Memory (Data): %u bytes\n", data_size);
  Serial.printf("Total Global/Static : %u bytes\n", bss_size + data_size);

  uint32_t free_heap = esp_get_free_heap_size();
  uint32_t min_free_heap = esp_get_minimum_free_heap_size();
  Serial.printf("Current Free Heap   : %u bytes\n", free_heap);
  Serial.printf("Minimum Free Heap   : %u bytes\n", min_free_heap);

  UBaseType_t stack_high_water_mark = uxTaskGetStackHighWaterMark(NULL);
  Serial.printf("Stack High WaterMark: %u bytes (Remaining)\n",
                (unsigned)(stack_high_water_mark * sizeof(StackType_t)));
  Serial.println("---------------------------------------------------------");
}
