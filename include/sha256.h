/*
 * sha256.h - SHA-256 hashing (FIPS 180-4) used for password storage.
 */
#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bit_len;
    unsigned char block[64];
    size_t block_len;
} Sha256;

void sha256_init(Sha256 *ctx);
void sha256_update(Sha256 *ctx, const void *data, size_t len);
void sha256_final(Sha256 *ctx, unsigned char digest[32]);

/* One-shot helper: writes 64 lowercase hex characters + '\0' */
void sha256_hex(const void *data, size_t len, char out[65]);

#endif /* SHA256_H */
