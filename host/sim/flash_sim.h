/**
 * @file flash_sim.h
 * @brief A simulated STM32F4 NOR flash with deterministic power-cut injection.
 *
 * The simulator enforces the physical rules the real part imposes (program
 * only into erased bytes, erase whole sectors, aligned writes) so that logic
 * bugs show up on a laptop rather than on a customer's device.
 *
 * Power-cut model: every program call of up to 256 bytes and every sector
 * erase counts as one "operation". If a budget is armed, the operation that
 * exhausts it is performed *partially* (a prefix of varying length is
 * programmed, or a sector is left with an erased prefix followed by random
 * garbage, the worst case of an interrupted erase) and every later call fails
 * with IB_ERR_POWER until flash_sim_power_on() is called. This reproduces the
 * two nasty real-world cases: a torn record and a half-erased sector.
 */
#ifndef FLASH_SIM_H
#define FLASH_SIM_H

#include <stdbool.h>
#include <stdint.h>

#include "ib/flash.h"

typedef struct {
    ib_flash_t iface;
    uint8_t *mem;            /**< Backing store for the whole flash.        */
    uint32_t base, size;
    long budget;             /**< Ops left before power cut; <0 = unarmed.  */
    bool dead;               /**< Power is off.                             */
    unsigned long ops;       /**< Operations performed (for statistics).   */
    unsigned long erases;
} flash_sim_t;

/** STM32F4-like geometry: 4x16K, 1x64K, 3x128K starting at 0x08000000. */
void flash_sim_init(flash_sim_t *s);
void flash_sim_free(flash_sim_t *s);
/** Cut power after `ops` more operations (0 = the very next one fails). */
void flash_sim_arm_power_cut(flash_sim_t *s, long ops);
/** Restore power and disarm. */
void flash_sim_power_on(flash_sim_t *s);
/** Copy raw bytes into flash, bypassing the NOR rules (factory programming). */
void flash_sim_load(flash_sim_t *s, uint32_t addr, const void *data, uint32_t len);
uint8_t *flash_sim_ptr(flash_sim_t *s, uint32_t addr);

#endif
