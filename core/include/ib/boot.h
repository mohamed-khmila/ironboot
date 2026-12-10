/**
 * @file boot.h
 * @brief The boot decision engine: verify, install, trial, confirm, revert.
 *
 *                   app: ib_request_update()
 *   CONFIRMED ----------------------------------> PENDING
 *      ^  ^                                          | verify SECONDARY
 *      |  |  app: ib_confirm()                       |   bad  -> CONFIRMED (REJECTED)
 *      |  +--------------- TRIAL <--- INSTALL <--- BACKUP
 *      |                     | attempts >= MAX         copy P->B, then S->P
 *      |                     v
 *      +------------------ REVERT  (copy B->P)
 *
 * Every arrow that involves flash work is *idempotent*: the step reads only
 * from a slot that the step does not modify, and the journal records the
 * step before it starts and after it ends. If power fails mid-step, the next
 * boot sees the same state and simply redoes the whole step.
 *
 *   step      reads     writes    why it is safe to redo
 *   BACKUP    PRIMARY   BACKUP    PRIMARY untouched until INSTALL
 *   INSTALL   SECONDARY PRIMARY   SECONDARY never written by the bootloader
 *   REVERT    BACKUP    PRIMARY   BACKUP untouched after BACKUP completed
 */
#ifndef IB_BOOT_H
#define IB_BOOT_H

#include <stdint.h>

#include "ib/flash.h"
#include "ib/image.h"
#include "ib/journal.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t primary, secondary, backup; /**< Slot addresses.            */
    uint32_t slot_size;
    uint32_t journal_a, journal_b, journal_size;
    uint8_t max_trial_boots;
} ib_config_t;

typedef enum {
    IB_BOOT_PRIMARY = 0,  /**< Jump to the image in the primary slot.     */
    IB_BOOT_RECOVERY = 1, /**< No valid image anywhere: stay in loader.   */
} ib_decision_t;

typedef struct {
    ib_decision_t decision;
    ib_header_t primary;      /**< Header of the image to boot.            */
    ib_record_t state;        /**< Journal state at hand-over.             */
} ib_boot_result_t;

/** Default configuration from layout.h. */
ib_config_t ib_default_config(void);

/**
 * @brief Run the bootloader state machine to completion.
 * @return IB_OK with a decision, or a flash error (on the host simulator
 *         IB_ERR_POWER means "the lights went out here").
 */
ib_err_t ib_boot(ib_flash_t *f, const ib_config_t *cfg, ib_boot_result_t *out);

/* ---- Application-side API (linked into the app, same flash driver) ---- */

/** Ask the bootloader to install the image already written to SECONDARY. */
ib_err_t ib_request_update(ib_flash_t *f, const ib_config_t *cfg);
/** Declare the running trial image healthy. No-op if already confirmed. */
ib_err_t ib_confirm(ib_flash_t *f, const ib_config_t *cfg);
/** Read the current journal state (e.g. to report last_event). */
ib_err_t ib_get_state(ib_flash_t *f, const ib_config_t *cfg, ib_record_t *out);

/** Copy one slot to another (erase + program + verify). Exposed for tests. */
ib_err_t ib_copy_slot(ib_flash_t *f, uint32_t src, uint32_t dst, uint32_t size);

#ifdef __cplusplus
}
#endif

#endif /* IB_BOOT_H */
