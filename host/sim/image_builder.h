/**
 * @file image_builder.h
 * @brief Build signed test images in C (mirrors tools/ironsign.py).
 */
#ifndef IMAGE_BUILDER_H
#define IMAGE_BUILDER_H

#include <stdint.h>

#include "ib/image.h"

/**
 * @brief Create a signed image of `payload_len` pseudo-random bytes.
 * @param seed     32-byte Ed25519 seed of the signing key.
 * @param out      Buffer of at least IB_HEADER_SIZE + payload_len bytes.
 * @return total image length.
 */
uint32_t build_image(uint8_t *out, uint32_t payload_len, uint8_t major, uint8_t minor, uint32_t build,
                     uint32_t counter, const uint8_t seed[32]);

#endif
