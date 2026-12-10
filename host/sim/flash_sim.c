/**
 * @file flash_sim.c
 * @brief Implementation of the simulated NOR flash.
 */
#include "flash_sim.h"

#include <stdlib.h>
#include <string.h>

static const uint32_t k_sectors[] = {0x4000, 0x4000, 0x4000, 0x4000, 0x10000, 0x20000, 0x20000, 0x20000};
#define NSECT (sizeof(k_sectors) / sizeof(k_sectors[0]))

static flash_sim_t *S(ib_flash_t *f) { return (flash_sim_t *)f->ctx; }

static bool in_range(flash_sim_t *s, uint32_t addr, size_t len)
{
    return addr >= s->base && len <= s->size && addr - s->base <= s->size - len;
}

/* Returns true if the operation may proceed fully; false if this is the one
 * that gets cut (caller performs a partial effect) */
static bool consume(flash_sim_t *s)
{
    s->ops++;
    if (s->budget < 0) {
        return true;
    }
    if (s->budget == 0) {
        s->dead = true;
        return false;
    }
    s->budget--;
    return true;
}

static uint32_t sim_sector_size(ib_flash_t *f, uint32_t addr)
{
    flash_sim_t *s = S(f);
    uint32_t a = s->base;
    for (unsigned i = 0; i < NSECT; ++i) {
        if (a == addr) return k_sectors[i];
        a += k_sectors[i];
    }
    return 0;
}

static ib_err_t sim_read(ib_flash_t *f, uint32_t addr, void *buf, size_t len)
{
    flash_sim_t *s = S(f);
    if (s->dead) return IB_ERR_POWER;
    if (!in_range(s, addr, len)) return IB_ERR_ARG;
    memcpy(buf, s->mem + (addr - s->base), len);
    return IB_OK;
}

static ib_err_t sim_program(ib_flash_t *f, uint32_t addr, const void *buf, size_t len)
{
    flash_sim_t *s = S(f);
    if (s->dead) return IB_ERR_POWER;
    if (!in_range(s, addr, len) || (addr % f->write_align) || (len % f->write_align) || len > 256) {
        return IB_ERR_ARG;
    }
    uint8_t *dst = s->mem + (addr - s->base);
    for (size_t i = 0; i < len; ++i) {
        if (dst[i] != 0xFF) return IB_ERR_FLASH; /* programming a non-erased byte */
    }
    const bool full = consume(s);
    /* Torn write: the part programs words in order, so a cut leaves a prefix
     * of some length. Vary that length deterministically with the cut point
     * so the torture test explores every possible tear. */
    const size_t n = full ? len : (size_t)((s->ops * 2654435761u) % (len / 4u)) * 4u;
    memcpy(dst, buf, n);
    return full ? IB_OK : IB_ERR_POWER;
}

static ib_err_t sim_erase(ib_flash_t *f, uint32_t addr)
{
    flash_sim_t *s = S(f);
    if (s->dead) return IB_ERR_POWER;
    const uint32_t ss = sim_sector_size(f, addr);
    if (ss == 0) return IB_ERR_ARG;
    const bool full = consume(s);
    s->erases++;
    uint8_t *p = s->mem + (addr - s->base);
    if (full) {
        memset(p, 0xFF, ss);
        return IB_OK;
    }
    /* Interrupted erase: cell contents are undefined. Model the worst case,
     * a random-length erased prefix followed by pseudo-random garbage. */
    const uint32_t erased = (uint32_t)((s->ops * 2246822519u) % ss);
    memset(p, 0xFF, erased);
    uint32_t x = (uint32_t)s->ops * 747796405u + 1u;
    for (uint32_t i = erased; i < ss; ++i) {
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        p[i] = (uint8_t)x;
    }
    return IB_ERR_POWER;
}

void flash_sim_init(flash_sim_t *s)
{
    memset(s, 0, sizeof(*s));
    s->base = 0x08000000u;
    for (unsigned i = 0; i < NSECT; ++i) s->size += k_sectors[i];
    s->mem = malloc(s->size);
    memset(s->mem, 0xFF, s->size);
    s->budget = -1;
    s->iface.read = sim_read;
    s->iface.program = sim_program;
    s->iface.erase_sector = sim_erase;
    s->iface.sector_size = sim_sector_size;
    s->iface.write_align = 4;
    s->iface.ctx = s;
}

void flash_sim_free(flash_sim_t *s) { free(s->mem); s->mem = NULL; }
void flash_sim_arm_power_cut(flash_sim_t *s, long ops) { s->budget = ops; s->dead = false; }
void flash_sim_power_on(flash_sim_t *s) { s->budget = -1; s->dead = false; }

void flash_sim_load(flash_sim_t *s, uint32_t addr, const void *data, uint32_t len)
{
    memcpy(s->mem + (addr - s->base), data, len);
}

uint8_t *flash_sim_ptr(flash_sim_t *s, uint32_t addr) { return s->mem + (addr - s->base); }
