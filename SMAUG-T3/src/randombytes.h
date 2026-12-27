// SPDX-License-Identifier: MIT

#ifndef SMAUGT_RANDOMBYTES_H
#define SMAUGT_RANDOMBYTES_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "esp_random.h"

/* Integration namespace: HAETAE exposes the same SUPERCOP helper symbol. */
#define randombytes smaugt_randombytes

int randombytes(uint8_t *x, size_t xlen);

#endif /* !SMAUGT_RANDOMBYTES_H */
