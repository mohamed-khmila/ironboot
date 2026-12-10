/**
 * @file flash.h
 * @brief The only interface between the boot logic and the hardware.
 *
 * Every flash access in ironboot goes through this small vtable. On the
 * target it is backed by the STM32F4 flash controller (port/stm32f4); on a PC
 * it is backed by a simulated NOR flash that can cut the power at any chosen
 * operation (host/sim). The boot logic cannot tell the difference, which is
 * what makes the power-failure torture test meaningful.
 *
 * NOR flash rules that the logic must respect (and the simulator enforces):
 *  - erased bytes read 0xFF;
 *  - programming can only turn 1 bits into 0 bits, so a location must be
 *    erased before it is written again;
 *  - erasing works on whole sectors, which on the STM32F4 are 16, 64 or
 *    128 KB, and takes up to a few seconds.
 */
#ifndef IB_FLASH_H
#define IB_FLASH_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    IB_OK = 0,
    IB_ERR_ARG = -1,      /**< Bad address, length or alignment.            */
    IB_ERR_FLASH = -2,    /**< Hardware reported an error / verify failed.  */
    IB_ERR_POWER = -3,    /**< Simulated power loss (host only).            */
    IB_ERR_IMAGE = -4,    /**< Image header malformed.                      */
    IB_ERR_HASH = -5,     /**< Payload hash mismatch.                       */
    IB_ERR_SIG = -6,      /**< Signature invalid or unknown key.            */
    IB_ERR_ROLLBACK = -7, /**< Security counter lower than allowed.         */
    IB_ERR_FULL = -8,     /**< Journal could not be compacted.              */
} ib_err_t;

typedef struct ib_flash {
    /** Read len bytes at absolute address addr. */
    ib_err_t (*read)(struct ib_flash *f, uint32_t addr, void *buf, size_t len);
    /** Program len bytes; addr and len must be multiples of write_align. */
    ib_err_t (*program)(struct ib_flash *f, uint32_t addr, const void *buf, size_t len);
    /** Erase the sector that starts exactly at addr. */
    ib_err_t (*erase_sector)(struct ib_flash *f, uint32_t addr);
    /** Size of the sector starting at addr, or 0 if addr is not a sector start. */
    uint32_t (*sector_size)(struct ib_flash *f, uint32_t addr);
    uint32_t write_align;
    void *ctx;
} ib_flash_t;

#ifdef __cplusplus
}
#endif

#endif /* IB_FLASH_H */
