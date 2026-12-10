/**
 * @file journal.h
 * @brief Power-fail-safe boot state, stored as an append-only log in flash.
 *
 * The problem: an update involves several long flash operations (erase and
 * copy 128 KB, three times). Power can disappear between any two of them, or
 * in the middle of one. After the next power-up the bootloader must know
 * *exactly* how far it got, without trusting any half-written data.
 *
 * The solution is a tiny journal, the same idea a database uses:
 *
 *  - The state is a 32-byte record protected by a CRC-32. Records are only
 *    ever *appended* into erased space, never modified in place, so a write
 *    torn by a power cut produces a record whose CRC fails; it is ignored
 *    and the previous record stays authoritative.
 *  - Each record carries a sequence number. The current state is the valid
 *    record with the highest sequence number in either journal sector.
 *  - When the active sector is full, the *other* sector (which holds only
 *    older records) is erased and the current state is re-written there with
 *    seq + 1. A cut during that erase leaves the active sector untouched; a
 *    cut after the new record is written simply makes the new sector active.
 *    At no instant is there zero valid copies of the state.
 *
 * Example: 16 KB per sector / 32 B per record = 512 records. A normal boot
 * writes nothing; an update writes about five records. Compaction (one
 * sector erase) is therefore needed only every ~100 updates, so the 10 000
 * erase-cycle endurance of STM32F4 flash is not a concern.
 */
#ifndef IB_JOURNAL_H
#define IB_JOURNAL_H

#include <stdbool.h>
#include <stdint.h>

#include "ib/flash.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IB_RECORD_SIZE 32u
#define IB_RECORD_MAGIC 0x524A4249u /* "IBJR" */

typedef enum {
    IB_ST_CONFIRMED = 1, /**< Primary slot holds a confirmed image.                 */
    IB_ST_PENDING = 2,   /**< App staged a new image in SECONDARY and asked for it. */
    IB_ST_BACKUP = 3,    /**< Copying PRIMARY -> BACKUP.                            */
    IB_ST_INSTALL = 4,   /**< Copying SECONDARY -> PRIMARY.                         */
    IB_ST_TRIAL = 5,     /**< New image installed, waiting for the app to confirm.  */
    IB_ST_REVERT = 6,    /**< Copying BACKUP -> PRIMARY.                            */
} ib_state_t;

/** Why the last transition happened; reported to the application. */
typedef enum {
    IB_EV_NONE = 0,
    IB_EV_INSTALLED = 1,      /**< New image confirmed by the application.  */
    IB_EV_REJECTED = 2,       /**< Staged image failed verification.        */
    IB_EV_REVERTED = 3,       /**< Trial image never confirmed: rolled back. */
    IB_EV_PRIMARY_RESTORED = 4,/**< Primary corrupt; restored from backup.  */
} ib_event_t;

typedef struct {
    uint32_t seq;
    uint8_t state;            /**< ib_state_t                                */
    uint8_t attempts;         /**< Trial boots so far.                       */
    uint8_t last_event;       /**< ib_event_t                                */
    uint8_t reserved;
    uint32_t security_counter;/**< Lowest counter an image may carry.        */
    uint32_t version_build;   /**< Informational: build of the primary.      */
} ib_record_t;

typedef struct {
    ib_flash_t *flash;
    uint32_t sector_addr[2];
    uint32_t sector_size;     /**< Usable bytes per journal sector.          */
    int active;               /**< Index of the sector holding `current`.    */
    uint32_t next_offset;     /**< Next free record slot in the active sector. */
    bool has_record;
    ib_record_t current;
} ib_journal_t;

/** Scan both sectors and find the current state. Never writes. */
ib_err_t ib_journal_open(ib_journal_t *j, ib_flash_t *f, uint32_t sector_a, uint32_t sector_b,
                         uint32_t sector_size);

/** Append a new state (seq is assigned automatically). Compacts if needed. */
ib_err_t ib_journal_append(ib_journal_t *j, const ib_record_t *rec);

uint32_t ib_crc32(const void *data, uint32_t len);

#ifdef __cplusplus
}
#endif

#endif /* IB_JOURNAL_H */
