/**
 * @file image.c
 * @brief Header parsing and Ed25519 / SHA-512 verification.
 */
#include "ib/image.h"

#include <string.h>

#include "ib/layout.h"
#include "monocypher-ed25519.h"
#include "monocypher.h"

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

ib_err_t ib_image_read_header(ib_flash_t *f, uint32_t slot_addr, uint32_t slot_size, ib_header_t *out)
{
    uint8_t raw[IB_HDR_SIG_OFFSET + 64];
    ib_err_t err = f->read(f, slot_addr, raw, sizeof(raw));
    if (err != IB_OK) {
        return err;
    }
    if (rd32(&raw[0x00]) != IB_MAGIC || rd16(&raw[0x04]) != IB_HDR_VERSION ||
        rd16(&raw[0x06]) != IB_HEADER_SIZE) {
        return IB_ERR_IMAGE;
    }
    const uint32_t size = rd32(&raw[0x08]);
    if (size == 0u || size > slot_size - IB_HEADER_SIZE) {
        return IB_ERR_IMAGE; /* also protects the hash loop from reading past the slot */
    }
    out->image_size = size;
    out->version.major = raw[0x10];
    out->version.minor = raw[0x11];
    out->version.patch = rd16(&raw[0x12]);
    out->version.build = rd32(&raw[0x14]);
    out->security_counter = rd32(&raw[0x18]);
    memcpy(out->key_id, &raw[0x20], IB_KEY_ID_LEN);
    memcpy(out->payload_hash, &raw[0x28], 64);
    memcpy(out->signature, &raw[IB_HDR_SIG_OFFSET], 64);
    memcpy(out->signed_bytes, raw, IB_HDR_SIGNED_LEN);
    return IB_OK;
}

static const ib_trusted_key_t *find_key(const uint8_t *key_id)
{
    for (unsigned i = 0; i < ib_trusted_key_count; ++i) {
        if (memcmp(ib_trusted_keys[i].key_id, key_id, IB_KEY_ID_LEN) == 0) {
            return &ib_trusted_keys[i];
        }
    }
    return NULL;
}

/* Constant-time comparison: the hash is not secret, but this costs nothing
 * and removes a whole class of questions in a security review. */
static int ct_equal(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; ++i) {
        d |= (uint8_t)(a[i] ^ b[i]);
    }
    return d == 0;
}

ib_err_t ib_image_verify(ib_flash_t *f, uint32_t slot_addr, uint32_t slot_size, uint32_t min_counter,
                         ib_header_t *out)
{
    ib_header_t h;
    ib_err_t err = ib_image_read_header(f, slot_addr, slot_size, &h);
    if (err != IB_OK) {
        return err;
    }
    const ib_trusted_key_t *key = find_key(h.key_id);
    if (key == NULL) {
        return IB_ERR_SIG;
    }
    if (crypto_ed25519_check(h.signature, key->public_key, h.signed_bytes, IB_HDR_SIGNED_LEN) != 0) {
        return IB_ERR_SIG;
    }
    /* Only an authentic header is trusted for its counter. */
    if (h.security_counter < min_counter) {
        return IB_ERR_ROLLBACK;
    }

    crypto_sha512_ctx ctx;
    crypto_sha512_init(&ctx);
    uint8_t chunk[256];
    uint32_t addr = slot_addr + IB_HEADER_SIZE;
    uint32_t left = h.image_size;
    while (left > 0u) {
        const uint32_t n = left < sizeof(chunk) ? left : (uint32_t)sizeof(chunk);
        err = f->read(f, addr, chunk, n);
        if (err != IB_OK) {
            return err;
        }
        crypto_sha512_update(&ctx, chunk, n);
        addr += n;
        left -= n;
    }
    uint8_t digest[64];
    crypto_sha512_final(&ctx, digest);
    if (!ct_equal(digest, h.payload_hash, sizeof(digest))) {
        return IB_ERR_HASH;
    }
    if (out != NULL) {
        *out = h;
    }
    return IB_OK;
}
