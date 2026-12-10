/* Image verification: every way an attacker or a bad flash could alter an
 * image must be rejected, and with the right error code. */
#include <string.h>

#include "flash_sim.h"
#include "ib/image.h"
#include "ib/layout.h"
#include "image_builder.h"
#include "monocypher-ed25519.h"
#include "test_seeds.h"
#include "vtest.h"

static flash_sim_t fs;
static uint8_t img[IB_SLOT_SIZE];
static uint32_t len;

static void setup(uint32_t counter, const uint8_t *seed)
{
    flash_sim_free(&fs);
    flash_sim_init(&fs);
    len = build_image(img, 20000, 1, 2, 77, counter, seed);
    flash_sim_load(&fs, IB_PRIMARY_ADDR, img, len);
}

static ib_err_t verify(uint32_t min_counter)
{
    ib_header_t h;
    return ib_image_verify(&fs.iface, IB_PRIMARY_ADDR, IB_SLOT_SIZE, min_counter, &h);
}

static void test_valid_image_verifies_and_parses(void)
{
    setup(5, k_dev_seed);
    ib_header_t h;
    CHECK(ib_image_verify(&fs.iface, IB_PRIMARY_ADDR, IB_SLOT_SIZE, 0, &h) == IB_OK);
    CHECK(h.version.major == 1 && h.version.minor == 2 && h.version.build == 77);
    CHECK(h.security_counter == 5);
    CHECK(h.image_size == 20000);
}

static void test_rotation_key_is_trusted(void)
{
    setup(0, k_rotation_seed);
    CHECK(verify(0) == IB_OK);
}

static void test_untrusted_key_rejected(void)
{
    setup(0, k_attacker_seed);
    CHECK(verify(0) == IB_ERR_SIG);
}

static void test_any_payload_bit_flip_rejected(void)
{
    setup(0, k_dev_seed);
    const uint32_t offs[] = {IB_HEADER_SIZE, IB_HEADER_SIZE + 1234, len - 1};
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t *p = flash_sim_ptr(&fs, IB_PRIMARY_ADDR + offs[i]);
        *p ^= 0x01;
        CHECK(verify(0) == IB_ERR_HASH);
        *p ^= 0x01;
    }
    CHECK(verify(0) == IB_OK);
}

static void test_every_signed_header_byte_is_protected(void)
{
    /* Flip each byte of the signed region in turn (skipping the magic and
     * sizes, which are rejected earlier as IB_ERR_IMAGE). */
    setup(0, k_dev_seed);
    int all_rejected = 1;
    for (uint32_t off = 0x0C; off < IB_HDR_SIGNED_LEN; ++off) {
        uint8_t *p = flash_sim_ptr(&fs, IB_PRIMARY_ADDR + off);
        *p ^= 0x80;
        if (verify(0) == IB_OK) all_rejected = 0;
        *p ^= 0x80;
    }
    CHECK(all_rejected);
}

static void test_signature_tamper_rejected(void)
{
    setup(0, k_dev_seed);
    uint8_t *p = flash_sim_ptr(&fs, IB_PRIMARY_ADDR + IB_HDR_SIG_OFFSET + 10);
    *p ^= 0x04;
    CHECK(verify(0) == IB_ERR_SIG);
}

static void test_rollback_protection(void)
{
    setup(3, k_dev_seed);
    CHECK(verify(3) == IB_OK);
    CHECK(verify(4) == IB_ERR_ROLLBACK);
}

static void test_malformed_headers(void)
{
    setup(0, k_dev_seed);
    uint8_t *size = flash_sim_ptr(&fs, IB_PRIMARY_ADDR + 0x08);
    const uint8_t saved = size[2];
    size[2] = 0x7F; /* image_size ~ 8 MB: larger than the slot */
    CHECK(verify(0) == IB_ERR_IMAGE);
    size[2] = saved;
    flash_sim_free(&fs);
    flash_sim_init(&fs); /* erased slot */
    CHECK(verify(0) == IB_ERR_IMAGE);
}

static void test_python_and_c_key_ids_agree(void)
{
    /* keys_dev.c was produced by tools/ironsign.py from the PEM file; derive
     * the public key from the same seed with Monocypher and compare. */
    uint8_t sk[64], pk[32], seed[32], h[64];
    memcpy(seed, k_dev_seed, 32);
    crypto_ed25519_key_pair(sk, pk, seed);
    crypto_sha512(h, pk, 32);
    CHECK(memcmp(ib_trusted_keys[0].public_key, pk, 32) == 0);
    CHECK(memcmp(ib_trusted_keys[0].key_id, h, IB_KEY_ID_LEN) == 0);
}

int main(void)
{
    flash_sim_init(&fs);
    RUN(test_valid_image_verifies_and_parses);
    RUN(test_rotation_key_is_trusted);
    RUN(test_untrusted_key_rejected);
    RUN(test_any_payload_bit_flip_rejected);
    RUN(test_every_signed_header_byte_is_protected);
    RUN(test_signature_tamper_rejected);
    RUN(test_rollback_protection);
    RUN(test_malformed_headers);
    RUN(test_python_and_c_key_ids_agree);
    flash_sim_free(&fs);
    return vtest_summary();
}
