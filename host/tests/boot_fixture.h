/* Shared fixture: a device with v1 confirmed in PRIMARY and v2 staged. */
#ifndef BOOT_FIXTURE_H
#define BOOT_FIXTURE_H

#include <string.h>

#include "flash_sim.h"
#include "ib/boot.h"
#include "ib/layout.h"
#include "image_builder.h"
#include "test_seeds.h"

static uint8_t g_v1[IB_SLOT_SIZE], g_v2[IB_SLOT_SIZE];
static uint32_t g_v1_len, g_v2_len;

static void fixture_images(void)
{
    g_v1_len = build_image(g_v1, 24000, 1, 0, 100, 1, k_dev_seed);
    g_v2_len = build_image(g_v2, 31000, 2, 0, 200, 2, k_dev_seed);
}

/* Fresh device: v1 factory-programmed into PRIMARY. */
static void fixture_device(flash_sim_t *fs)
{
    flash_sim_free(fs);
    flash_sim_init(fs);
    flash_sim_load(fs, IB_PRIMARY_ADDR, g_v1, g_v1_len);
}

/* The application downloads v2 into SECONDARY and asks for it. */
static void fixture_stage(flash_sim_t *fs, const uint8_t *img, uint32_t len)
{
    const ib_config_t c = ib_default_config();
    fs->iface.erase_sector(&fs->iface, IB_SECONDARY_ADDR);
    flash_sim_load(fs, IB_SECONDARY_ADDR, img, len);
    (void)ib_request_update(&fs->iface, &c);
}

static int primary_is(flash_sim_t *fs, const uint8_t *img, uint32_t len)
{
    return memcmp(flash_sim_ptr(fs, IB_PRIMARY_ADDR), img, len) == 0;
}

#endif
