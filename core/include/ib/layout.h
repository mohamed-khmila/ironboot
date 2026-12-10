/**
 * @file layout.h
 * @brief Flash map for STM32F405/F411 (sectors 0-7, 512 KB).
 *
 *  0x0800_0000  S0-S2  48 KB   bootloader (ironboot)
 *  0x0800_C000  S3     16 KB   journal A   \ ping-pong, power-safe
 *  0x0801_0000  S4     64 KB   journal B   / state log
 *  0x0802_0000  S5    128 KB   PRIMARY slot   (the image that executes)
 *  0x0804_0000  S6    128 KB   SECONDARY slot (where the app stages updates)
 *  0x0806_0000  S7    128 KB   BACKUP slot    (previous image, for revert)
 *
 * Each slot starts with a 512-byte signed header; the application's vector
 * table follows at slot + 0x200 (Cortex-M4 VTOR needs 512-byte alignment for
 * the 98-entry STM32F4 table).
 */
#ifndef IB_LAYOUT_H
#define IB_LAYOUT_H

#define IB_FLASH_BASE        0x08000000u
#define IB_BOOT_ADDR         0x08000000u
#define IB_BOOT_SIZE         0x0000C000u
#define IB_JOURNAL_A_ADDR    0x0800C000u
#define IB_JOURNAL_A_SIZE    0x00004000u
#define IB_JOURNAL_B_ADDR    0x08010000u
#define IB_JOURNAL_B_SIZE    0x00004000u /* only the first 16 KB of S4 are used */
#define IB_PRIMARY_ADDR      0x08020000u
#define IB_SECONDARY_ADDR    0x08040000u
#define IB_BACKUP_ADDR       0x08060000u
#define IB_SLOT_SIZE         0x00020000u
#define IB_HEADER_SIZE       0x00000200u
#define IB_APP_ENTRY_ADDR    (IB_PRIMARY_ADDR + IB_HEADER_SIZE)

/** Unconfirmed boots of a new image before it is reverted. */
#define IB_MAX_TRIAL_BOOTS   3u

#endif /* IB_LAYOUT_H */
