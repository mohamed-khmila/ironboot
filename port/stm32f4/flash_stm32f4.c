/**
 * @file flash_stm32f4.c
 * @brief STM32F4 flash driver: unlock, sector erase, 32-bit programming.
 *
 * Notes from the reference manual that shaped this code:
 *  - The CPU stalls on any flash read while an erase or program is running,
 *    so code may run from flash; it simply waits. A 128 KB sector erase takes
 *    1-2 s typically, up to 4 s worst case, so the watchdog (if enabled by
 *    the product) must be refreshed or configured accordingly.
 *  - Sticky error flags must be cleared before each operation, or a stale
 *    PGSERR from an earlier fault makes every later operation fail.
 *  - After erasing or programming, the data cache may still hold the old
 *    contents of the affected lines; it is reset so read-back verification
 *    sees what is really in the array.
 */
#include "flash_stm32f4.h"

#include <string.h>

#include "ib/layout.h"
#include "regs.h"

static const uint32_t k_sector_size[] = {0x4000, 0x4000, 0x4000, 0x4000, 0x10000, 0x20000, 0x20000, 0x20000};
#define NSECT (sizeof(k_sector_size) / sizeof(k_sector_size[0]))

static int sector_index(uint32_t addr)
{
    uint32_t a = IB_FLASH_BASE;
    for (unsigned i = 0; i < NSECT; ++i) {
        if (a == addr) return (int)i;
        a += k_sector_size[i];
    }
    return -1;
}

static void unlock(void)
{
    if (FLASH_CR & FLASH_CR_LOCK) {
        FLASH_KEYR = FLASH_KEY1;
        FLASH_KEYR = FLASH_KEY2;
    }
}

static void lock(void) { FLASH_CR |= FLASH_CR_LOCK; }

static ib_err_t wait_done(void)
{
    while (FLASH_SR & FLASH_SR_BSY) {
    }
    const uint32_t sr = FLASH_SR;
    FLASH_SR = sr & (FLASH_SR_ERRORS | FLASH_SR_EOP); /* write-1-to-clear */
    return (sr & FLASH_SR_ERRORS) ? IB_ERR_FLASH : IB_OK;
}

static void flush_dcache(void)
{
    FLASH_ACR &= ~FLASH_ACR_DCEN;
    FLASH_ACR |= FLASH_ACR_DCRST;
    FLASH_ACR &= ~FLASH_ACR_DCRST;
    FLASH_ACR |= FLASH_ACR_DCEN;
}

static ib_err_t f_read(ib_flash_t *f, uint32_t addr, void *buf, size_t len)
{
    (void)f;
    memcpy(buf, (const void *)(uintptr_t)addr, len); /* flash is memory-mapped */
    return IB_OK;
}

static ib_err_t f_erase(ib_flash_t *f, uint32_t addr)
{
    (void)f;
    const int snb = sector_index(addr);
    if (snb < (int)(IB_BOOT_SIZE / 0x4000u)) {
        return IB_ERR_ARG; /* never erase the bootloader itself */
    }
    unlock();
    (void)wait_done();
    FLASH_CR = FLASH_CR_SER | ((uint32_t)snb << FLASH_CR_SNB_POS) | FLASH_CR_PSIZE32;
    FLASH_CR |= FLASH_CR_STRT;
    const ib_err_t err = wait_done();
    FLASH_CR &= ~FLASH_CR_SER;
    lock();
    flush_dcache();
    return err;
}

static ib_err_t f_program(ib_flash_t *f, uint32_t addr, const void *buf, size_t len)
{
    (void)f;
    if ((addr & 3u) || (len & 3u) || addr < IB_BOOT_ADDR + IB_BOOT_SIZE) {
        return IB_ERR_ARG;
    }
    const uint8_t *src = buf;
    unlock();
    (void)wait_done();
    FLASH_CR = FLASH_CR_PG | FLASH_CR_PSIZE32;
    ib_err_t err = IB_OK;
    for (size_t i = 0; i < len && err == IB_OK; i += 4) {
        uint32_t w;
        memcpy(&w, src + i, 4); /* src may be unaligned */
        *(volatile uint32_t *)(uintptr_t)(addr + i) = w;
        err = wait_done();
    }
    FLASH_CR &= ~FLASH_CR_PG;
    lock();
    flush_dcache();
    return err;
}

static uint32_t f_sector_size(ib_flash_t *f, uint32_t addr)
{
    (void)f;
    const int i = sector_index(addr);
    return i < 0 ? 0u : k_sector_size[i];
}

static ib_flash_t g_flash = {
    .read = f_read,
    .program = f_program,
    .erase_sector = f_erase,
    .sector_size = f_sector_size,
    .write_align = 4,
    .ctx = 0,
};

ib_flash_t *stm32f4_flash(void) { return &g_flash; }
