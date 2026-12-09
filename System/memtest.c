#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#define ALLOCATE_BLOCK_SIZE (32768U)
#define MAX_BLOCK           (32U)

static uint32_t prng_next(uint32_t *state) {
    uint32_t x = *state;
    if (x == 0U) {
        x = 0xA5A55A5AU;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static int blkTestWrite(void *adr) {
    uint32_t seed = (uint32_t)(uintptr_t)adr;
    uint8_t *p = (uint8_t *)adr;
    for (uint32_t i = 0; i < ALLOCATE_BLOCK_SIZE; i++) {
        p[i] = (uint8_t)(prng_next(&seed) & 0xFFU);
    }
    return 0;
}

static void *blkCheck(void *adr) {
    uint32_t seed = (uint32_t)(uintptr_t)adr;
    uint8_t *p = (uint8_t *)adr;
    for (uint32_t i = 0; i < ALLOCATE_BLOCK_SIZE; i++) {
        uint8_t expected = (uint8_t)(prng_next(&seed) & 0xFFU);
        if (p[i] != expected) {
            printf("ERROR Detected at: %p, expected %02x != got %02x\n",
                   (void *)&p[i], expected, p[i]);
            return &p[i];
        }
    }
    return NULL;
}

void memtest(uint32_t testSize) {
    void *addr[MAX_BLOCK];

    uint32_t blks = testSize / ALLOCATE_BLOCK_SIZE;
    if (blks == 0U) {
        blks = 1U;
    }
    if (blks > MAX_BLOCK) {
        blks = MAX_BLOCK;
    }

    for (uint32_t i = 0; i < blks; i++) {
        addr[i] = malloc(ALLOCATE_BLOCK_SIZE);
        if (addr[i] == NULL) {
            printf("Failed to allocate mem block:%lu\n", (unsigned long)i);
            for (uint32_t j = i; j > 0U; j--) {
                free(addr[j - 1U]);
            }
            return;
        }
    }

    for (uint32_t i = 0; i < blks; i++) {
        blkTestWrite(addr[i]);
    }

    for (uint32_t i = 0; i < blks; i++) {
        if (blkCheck(addr[i]) != NULL) {
            break;
        }
    }

    for (uint32_t i = 0; i < blks; i++) {
        free(addr[i]);
    }

    printf("MEMTEST FINISH.\n");
}
