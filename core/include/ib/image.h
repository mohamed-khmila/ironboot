/**
 * @file image.h
 * @brief Signed image format and verification.
 *
 * Header layout (512 bytes, little endian, explicit offsets so that the
 * format never depends on compiler struct packing):
 *
 *   off  size  field
 *   0x00   4   magic            "IRNB" (0x424E5249)
 *   0x04   2   header_version   1
 *   0x06   2   header_size      512
 *   0x08   4   image_size       payload bytes that follow the header
 *   0x0C   4   flags            reserved, 0
 *   0x10   1   version.major
 *   0x11   1   version.minor
 *   0x12   2   version.patch
 *   0x14   4   version.build
 *   0x18   4   security_counter anti-rollback epoch
 *   0x1C   4   reserved
 *   0x20   8   key_id           first 8 bytes of SHA-512(public key)
 *   0x28  64   payload_sha512
 *   0x68 152   reserved (0)
 *   0x100 64   ed25519 signature over bytes 0x000..0x0FF
 *   0x140 192  padding (0xFF)
 *
 * The signature covers the header, and the header contains the payload hash,
 * so one 64-byte signature authenticates the whole image. Verification is
 * deliberately ordered from cheapest to most expensive: magic and sizes,
 * then key lookup, then the signature over 256 bytes, and only then the
 * SHA-512 over up to 128 KB of payload. Garbage is rejected in microseconds.
 */
#ifndef IB_IMAGE_H
#define IB_IMAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "ib/flash.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IB_MAGIC            0x424E5249u
#define IB_HDR_VERSION      1u
#define IB_HDR_SIGNED_LEN   0x100u
#define IB_HDR_SIG_OFFSET   0x100u
#define IB_KEY_ID_LEN       8u

typedef struct {
    uint8_t major, minor;
    uint16_t patch;
    uint32_t build;
} ib_version_t;

typedef struct {
    uint32_t image_size;
    ib_version_t version;
    uint32_t security_counter;
    uint8_t key_id[IB_KEY_ID_LEN];
    uint8_t payload_hash[64];
    uint8_t signature[64];
    uint8_t signed_bytes[IB_HDR_SIGNED_LEN];
} ib_header_t;

typedef struct {
    uint8_t key_id[IB_KEY_ID_LEN];
    uint8_t public_key[32];
} ib_trusted_key_t;

/** Keys the bootloader trusts. Generated into keys.c by tools/ironsign.py. */
extern const ib_trusted_key_t ib_trusted_keys[];
extern const unsigned ib_trusted_key_count;

/** Parse and sanity-check the header of the slot at slot_addr. */
ib_err_t ib_image_read_header(ib_flash_t *f, uint32_t slot_addr, uint32_t slot_size, ib_header_t *out);

/**
 * @brief Full verification of the image in a slot.
 * @param min_counter  Reject images whose security counter is lower.
 * @param out          Optional: parsed header on success.
 */
ib_err_t ib_image_verify(ib_flash_t *f, uint32_t slot_addr, uint32_t slot_size, uint32_t min_counter,
                         ib_header_t *out);

#ifdef __cplusplus
}
#endif

#endif /* IB_IMAGE_H */
