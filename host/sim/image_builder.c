#include "image_builder.h"

#include <string.h>

#include "ib/layout.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

uint32_t build_image(uint8_t *out, uint32_t payload_len, uint8_t major, uint8_t minor, uint32_t build,
                     uint32_t counter, const uint8_t seed[32])
{
    uint8_t sk[64], pk[32], s[32];
    memcpy(s, seed, 32); /* key_pair wipes its seed argument */
    crypto_ed25519_key_pair(sk, pk, s);

    uint8_t *payload = out + IB_HEADER_SIZE;
    uint32_t x = 0x12345678u ^ build;
    for (uint32_t i = 0; i < payload_len; ++i) {
        x = x * 1664525u + 1013904223u;
        payload[i] = (uint8_t)(x >> 24);
    }
    memset(out, 0x00, IB_HDR_SIGNED_LEN);
    memset(out + IB_HDR_SIGNED_LEN, 0xFF, IB_HEADER_SIZE - IB_HDR_SIGNED_LEN);
    put32(&out[0x00], IB_MAGIC);
    out[0x04] = IB_HDR_VERSION; out[0x05] = 0;
    out[0x06] = (uint8_t)IB_HEADER_SIZE; out[0x07] = (uint8_t)(IB_HEADER_SIZE >> 8);
    put32(&out[0x08], payload_len);
    out[0x10] = major; out[0x11] = minor;
    put32(&out[0x14], build);
    put32(&out[0x18], counter);
    uint8_t h[64];
    crypto_sha512(h, pk, 32);
    memcpy(&out[0x20], h, IB_KEY_ID_LEN);
    crypto_sha512(&out[0x28], payload, payload_len);
    crypto_ed25519_sign(&out[IB_HDR_SIG_OFFSET], sk, out, IB_HDR_SIGNED_LEN);
    crypto_wipe(sk, sizeof(sk));
    return IB_HEADER_SIZE + payload_len;
}
