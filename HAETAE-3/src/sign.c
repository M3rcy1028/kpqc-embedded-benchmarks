#include <Arduino.h>
#include "esp_task_wdt.h"

#include "sign.h"
#include "packing.h"
#include "params.h"
#include "poly.h"
#include "polyfix.h"
#include "polymat.h"
#include "polyvec.h"
#include "randombytes.h"
#include "symmetric.h"
#include <inttypes.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

/// 추가됨
// ---------------- Debug macros ----------------
#ifndef HAETAE_DBG
#define HAETAE_DBG 0   // 0으로 바꾸면 로그 꺼짐
#endif

#if HAETAE_DBG
static volatile unsigned int g_dbg_counter = 0;
#define DBG_LIMIT 200

static inline void dbg_mark_(const char *file, int line, const char *tag) {
    if (g_dbg_counter < DBG_LIMIT) {
        printf("[DBG] %s:%d %s\n", file, line, tag);
        fflush(stdout);
        g_dbg_counter++;
    }
}

static inline void dbg_u32_(const char *file, int line, const char *tag, unsigned long v) {
    if (g_dbg_counter < DBG_LIMIT) {
        printf("[DBG] %s:%d %s = %lu\n", file, line, tag, v);
        fflush(stdout);
        g_dbg_counter++;
    }
}

#define DBG_MARK(tag) dbg_mark_(__FILE__, __LINE__, (tag))
#define DBG_U32(tag, v) dbg_u32_(__FILE__, __LINE__, (tag), (unsigned long)(v))

#else
#define DBG_MARK(tag) ((void)0)
#define DBG_U32(tag, v) ((void)0)
#endif

// reject 루프가 길어질 때 WDT 피하려고 가끔 CPU 양보
static inline void haetae_yield_feed_u16(uint16_t ctr) {
    // 16번에 1번만 양보
    if ((ctr & 0xF) == 0) {
        yield();
    }
}
///

/*************************************************
 * Name:        crypto_sign_keypair
 **************************************************/
int crypto_sign_keypair(uint8_t *pk, uint8_t *sk) {
    DBG_MARK("keypair: enter");

    static uint8_t seedbuf[2 * SEEDBYTES + CRHBYTES] = {0};
    uint16_t nonce = 0;
    const uint8_t *rhoprime, *sigma, *key;
    static polyvecm A[K], s1, s1hat;
    static polyveck b, s2;
#if D > 0
    static polyveck a, b0;
#else
    static polyveck s2hat;
#endif
    static xof256_state state;

    randombytes(seedbuf, SEEDBYTES);

    // Sample seeds with entropy \rho
    DBG_MARK("keypair: xof absorb/squeeze seedbuf");
    xof256_absorbe_once(&state, seedbuf, SEEDBYTES);
    xof256_squeeze(seedbuf, 2 * SEEDBYTES + CRHBYTES, &state);

    rhoprime = seedbuf;
    sigma = rhoprime + SEEDBYTES;
    key = sigma + CRHBYTES;

    // Expand Matrix A0 and vector a
    DBG_MARK("keypair: polymatkm_expand(A, rhoprime)");
    polymatkm_expand(A, rhoprime);

#if D > 0 // 라운딩 필요함
    /**********************************************
     * If there is rounding (D > 0), we need another polyveck a.
     **********************************************/
    DBG_MARK("keypair: D>0 polyveck_expand(a)");
    polyveck_expand(&a, rhoprime);

reject:
    // DBG_U32("keypair: nonce", nonce);

    // Sample secret vectors s1 and s2
    DBG_MARK("keypair: sample s1,s2");
    polyvecmk_uniform_eta(&s1, &s2, sigma, nonce);
    nonce += M + K;

    // b = a + A0 * s1 + s2 mod q
    DBG_MARK("keypair: compute b = a + A0*s1 + s2");
    s1hat = s1;
    polyvecm_ntt(&s1hat);
    polymatkm_pointwise_montgomery(&b, A, &s1hat);
    polyveck_invntt_tomont(&b);
    polyveck_add(&b, &b, &s2);
    polyveck_add(&b, &b, &a);
    polyveck_freeze(&b);

    // round off D bits
    DBG_MARK("keypair: decompose/subtract");
    polyveck_decompose_vk(&b0, &b);
    polyveck_sub(&s2, &s2, &b0);

    DBG_MARK("keypair: sqsing_value");
    int64_t squared_singular_value = polyvecmk_sqsing_value(&s1, &s2);
    if (squared_singular_value > GAMMA * GAMMA * N) {
        DBG_MARK("keypair: reject -> goto reject");
        goto reject;
    }
#else
    /**********************************************
     * If there is no rounding (D == 0), we store -2b directly in NTT domain.
     **********************************************/
reject:
    // DBG_U32("keypair: nonce", nonce);

    // Sample secret vectors s1 and s2
    DBG_MARK("keypair: sample s1,s2");
    polyvecmk_uniform_eta(&s1, &s2, sigma, nonce);
    nonce += M + K;

    DBG_MARK("keypair: sqsing_value");
    int64_t squared_singular_value = polyvecmk_sqsing_value(&s1, &s2);
    if (squared_singular_value > GAMMA * GAMMA * N) {
        DBG_MARK("keypair: reject -> goto reject");
        goto reject;
    }

    // b = A0 * s1 + s2 mod q
    DBG_MARK("keypair: compute b = A0*s1 + s2 (NTT path)");
    s1hat = s1;
    s2hat = s2;
    polyvecm_ntt(&s1hat);
    polyveck_ntt(&s2hat);
    polymatkm_pointwise_montgomery(&b, A, &s1hat);
    polyveck_frommont(&b);
    polyveck_add(&b, &b, &s2hat);
    polyveck_double_negate(&b);
    polyveck_caddq(&b); // directly compute and store NTT(-2b)
#endif

    DBG_MARK("keypair: pack_pk");
    pack_pk(pk, &b, rhoprime);

    DBG_MARK("keypair: pack_sk");
    pack_sk(sk, pk, &s1, &s2, key);

    DBG_MARK("keypair: exit");
    return 0;
}

/*************************************************
 * Name:        crypto_sign_signature
 **************************************************/
int crypto_sign_signature(uint8_t *sig, size_t *siglen, const uint8_t *m,
                          size_t mlen, const uint8_t *sk) {

    DBG_MARK("sign: enter");

    static uint8_t buf[POLYVECK_HIGHBITS_PACKEDBYTES + POLYC_PACKEDBYTES] = {0};
    static uint8_t seedbuf[CRHBYTES] = {0}, key[SEEDBYTES] = {0};
    static uint8_t mu[SEEDBYTES] = {0};
    uint8_t b = 0;                  // one bit
    uint16_t counter = 0;
    uint64_t reject1, reject2;

    static polyvecm s1;
    static polyvecl A1[K], cs1;
    static polyveck s2, cs2, highbits, Ay;
    static polyfixvecl y1, z1, z1tmp;
    static polyfixveck y2, z2, z2tmp;
    static polyvecl z1rnd; // round of z1
    static polyvecl hb_z1, lb_z1;
    static polyveck z2rnd, h, htmp; // round of z2
    static poly c, chat, z1rnd0, lsb;

    xof256_state state;

    unsigned int i;

    // Unpack secret key
    DBG_MARK("sign: unpack_sk");
    unpack_sk(A1, &s1, &s2, key, sk);

    DBG_MARK("sign: hash mu/seedbuf");
    xof256_absorbe_twice(&state, sk, CRYPTO_PUBLICKEYBYTES, m, mlen);
    xof256_squeeze(mu, SEEDBYTES, &state);
    xof256_absorbe_twice(&state, key, SEEDBYTES, mu, SEEDBYTES);
    xof256_squeeze(seedbuf, CRHBYTES, &state);

    DBG_MARK("sign: NTT s1,s2");
    polyvecm_ntt(&s1);
    polyveck_ntt(&s2);

reject:
    DBG_U32("sign: counter", counter);

    haetae_yield_feed_u16(counter);   // 루프 들어갈 때 가끔 양보
    // esp_task_wdt_reset();

    /*------------------ 1. Sample y1 and y2 from hyperball ------------------*/
    DBG_MARK("sign: sample hyperball");
    counter = polyfixveclk_sample_hyperball(&y1, &y2, &b, seedbuf, counter);

    /*------------------- 2. Compute a chanllenge c --------------------------*/
    DBG_MARK("sign: round y");
    polyfixvecl_round(&z1rnd, &y1);
    polyfixveck_round(&z2rnd, &y2);

    // A * round(y) mod q
    DBG_MARK("sign: compute Ay");
    z1rnd0 = z1rnd.vec[0];
    polyvecl_ntt(&z1rnd);
    polymatkl_pointwise_montgomery(&Ay, A1, &z1rnd);
    polyveck_invntt_tomont(&Ay);
    polyveck_double(&z2rnd);
    polyveck_add(&Ay, &Ay, &z2rnd);

    // recover A * round(y) mod 2q
    DBG_MARK("sign: Ay fromcrt/freeze2q");
    polyveck_poly_fromcrt(&Ay, &Ay, &z1rnd0);
    polyveck_freeze2q(&Ay);

    // HighBits
    DBG_MARK("sign: highbits + lsb");
    polyveck_highbits_hint(&highbits, &Ay);
    poly_lsb(&lsb, &z1rnd0);

    // Pack
    DBG_MARK("sign: pack highbits/lsb");
    polyveck_pack_highbits(buf, &highbits);
    poly_pack_lsb(buf + POLYVECK_HIGHBITS_PACKEDBYTES, &lsb);

    // c = challenge
    DBG_MARK("sign: challenge");
    poly_challenge(&c, buf, mu);

    /*------------------- 3. Compute z = y + (-1)^b c * s --------------------*/
    DBG_MARK("sign: compute z");
    cs1.vec[0] = c;
    chat = c;
    poly_ntt(&chat);

    for (i = 1; i < L; ++i) {
        poly_pointwise_montgomery(&cs1.vec[i], &chat, &s1.vec[i - 1]);
        poly_invntt_tomont(&cs1.vec[i]);
    }
    polyveck_poly_pointwise_montgomery(&cs2, &s2, &chat);
    polyveck_invntt_tomont(&cs2);

    // z = y + (-1)^b cs
    polyvecl_cneg(&cs1, b & 1);
    polyveck_cneg(&cs2, b & 1);
    polyfixvecl_add(&z1, &y1, &cs1);
    polyfixveck_add(&z2, &y2, &cs2);

    // reject if norm(z) >= B'
    DBG_MARK("sign: reject tests");
    reject1 = ((uint64_t)B1SQ * LN * LN - polyfixveclk_sqnorm2(&z1, &z2)) >> 63;
    reject1 &= 1;

    polyfixvecl_double(&z1tmp, &z1);
    polyfixveck_double(&z2tmp, &z2);

    polyfixfixvecl_sub(&z1tmp, &z1tmp, &y1);
    polyfixfixveck_sub(&z2tmp, &z2tmp, &y2);

    reject2 =
        (polyfixveclk_sqnorm2(&z1tmp, &z2tmp) - (uint64_t)B0SQ * LN * LN) >> 63;
    reject2 &= 1;
    reject2 &= (b & 0x2) >> 1;

    if (reject1 | reject2) {
        DBG_MARK("sign: reject -> goto reject");
        yield();
        goto reject;
    }

    /*------------------- 4. Make a hint -------------------------------------*/
    DBG_MARK("sign: make hint");
    polyfixvecl_round(&z1rnd, &z1);
    polyfixveck_round(&z2rnd, &z2);

    polyveck_double(&z2rnd);
    polyveck_sub(&htmp, &Ay, &z2rnd);
    polyveck_freeze2q(&htmp);

    polyveck_highbits_hint(&htmp, &htmp);
    polyveck_sub(&h, &highbits, &htmp);
    polyveck_caddDQ2ALPHA(&h);

    /*------------------ Decompose(z1) and Pack signature -------------------*/
    DBG_MARK("sign: pack_sig");
    polyvecl_lowbits(&lb_z1, &z1rnd);
    polyvecl_highbits(&hb_z1, &z1rnd);

    if (pack_sig(sig, &c, &lb_z1, &hb_z1, &h)) {
        // DBG_MARK("sign: pack_sig reject -> goto reject");
        goto reject;
    }
    *siglen = CRYPTO_BYTES;

    DBG_MARK("sign: exit");
    return 0;
}

/*************************************************
 * Name:        crypto_sign_sign
 **************************************************/
int crypto_sign_sign(uint8_t *sm, size_t *smlen, const uint8_t *m, size_t mlen,
                     const uint8_t *sk) {
    size_t i;

    for (i = 0; i < mlen; ++i)
        sm[CRYPTO_BYTES + mlen - 1 - i] = m[mlen - 1 - i];
    crypto_sign_signature(sm, smlen, sm + CRYPTO_BYTES, mlen, sk);
    *smlen += mlen;
    return 0;
}

/*************************************************
 * Name:        crypto_sign_verify
 **************************************************/
int crypto_sign_verify(const uint8_t *sig, size_t siglen, const uint8_t *m,
                       size_t mlen, const uint8_t *pk) {
    DBG_MARK("verify: enter");

    unsigned int i;
    static uint8_t buf[POLYVECK_HIGHBITS_PACKEDBYTES + POLYC_PACKEDBYTES] = {0};
    static uint8_t rhoprime[SEEDBYTES] = {0}, mu[SEEDBYTES];
    static uint64_t sqnorm2;
    static polyvecl A1[K], z1;
    static polyveck b, highbits, h, z2, w;
#if D > 0
    static polyveck a;
#endif
    static poly c, cprime, wprime;

    xof256_state state;

    // Check signature length
    if (siglen != CRYPTO_BYTES) {
        DBG_MARK("verify: bad siglen");
        return -1;
    }

    // Unpack public key
    // DBG_MARK("verify: unpack_pk");
    unpack_pk(&b, rhoprime, pk);

    // Unpack signature
    // DBG_MARK("verify: unpack_sig");
    if (unpack_sig(&c, A1, &z1, &h, sig)) {
        DBG_MARK("verify: unpack_sig fail");
        return -1;
    }

    // Compose z1
    // DBG_MARK("verify: compose z1");
    for (i = 0; i < L; ++i) {
        poly_compose(&z1.vec[i], &z1.vec[i], &A1[0].vec[i]);
    }

    /*------------------- 1. Recover A1 --------------------------------------*/
    // DBG_MARK("verify: recover A1");
    polymatkl_expand(A1, rhoprime);
    polymatkl_double(A1);
#if D == 1
    polyveck_expand(&a, rhoprime);
    polyveck_double(&b);
    polyveck_sub(&b, &a, &b);
    polyveck_double(&b);
    polyveck_ntt(&b);
#elif D == 0
    // no action required
#else
#error "Not yet implemented."
#endif

    for (i = 0; i < K; ++i) {
        A1[i].vec[0] = b.vec[i];
    }

    /*------------------- 2. Compute \tilde{z}_2 -----------------------------*/
    // DBG_MARK("verify: compute z2 tilde");
    sqnorm2 = polyvecl_sqnorm2(&z1);
    poly_sub(&wprime, &z1.vec[0], &c);
    poly_lsb(&wprime, &wprime);

    polyvecl_ntt(&z1);
    polymatkl_pointwise_montgomery(&highbits, A1, &z1);
    polyveck_invntt_tomont(&highbits);

    polyveck_poly_fromcrt(&highbits, &highbits, &wprime);
    polyveck_freeze2q(&highbits);

    polyveck_highbits_hint(&w, &highbits);
    polyveck_add(&w, &w, &h);
    polyveck_csubDQ2ALPHA(&w);

    polyveck_mul_alpha(&z2, &w);
    polyveck_sub(&z2, &z2, &highbits);
    poly_add(&z2.vec[0], &z2.vec[0], &wprime);
    polyveck_reduce2q(&z2);
    polyveck_div2(&z2);

    if (sqnorm2 + polyveck_sqnorm2(&z2) > B2SQ) {
        DBG_MARK("verify: norm check fail");
        return -1;
    }

    /*------------------- 3. Compute c_seed' and Compare ---------------------*/
    // DBG_MARK("verify: pack+challenge compare");
    polyveck_pack_highbits(buf, &w);
    poly_pack_lsb(buf + POLYVECK_HIGHBITS_PACKEDBYTES, &wprime);

    xof256_absorbe_twice(&state, pk, CRYPTO_PUBLICKEYBYTES, m, mlen);
    xof256_squeeze(mu, SEEDBYTES, &state);

    poly_challenge(&cprime, buf, mu);

    for (i = 0; i < N; ++i) {
        if (c.coeffs[i] != cprime.coeffs[i]) {
            DBG_MARK("verify: c != cprime");
            return -1;
        }
    }

    DBG_MARK("verify: exit ok");
    return 0;
}

/*************************************************
 * Name:        crypto_sign_open
 **************************************************/
int crypto_sign_open(uint8_t *m, size_t *mlen, const uint8_t *sm, size_t smlen,
                     const uint8_t *pk) {
    DBG_MARK("open: enter");

    size_t i;

    if (smlen < CRYPTO_BYTES)
        goto badsig;

    *mlen = smlen - CRYPTO_BYTES;
    if (crypto_sign_verify(sm, CRYPTO_BYTES, sm + CRYPTO_BYTES, *mlen, pk))
        goto badsig;
    else {
        for (i = 0; i < *mlen; ++i)
            m[i] = sm[CRYPTO_BYTES + i];

        DBG_MARK("open: exit ok");
        return 0;
    }

badsig:
    DBG_MARK("open: badsig");
    *mlen = (size_t)-1;
    for (i = 0; i < smlen; ++i)
        m[i] = 0;

    return -1;
}
