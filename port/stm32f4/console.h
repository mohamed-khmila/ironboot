/**
 * @file console.h
 * @brief Tiny console: USART2 on hardware, ARM semihosting under QEMU.
 *
 * Semihosting traps into the debugger/emulator with `bkpt 0xAB`. On a real
 * board without a debugger attached that would HardFault, which is why the
 * backend is chosen at build time (IB_CONSOLE_SEMIHOST for the CI/QEMU build).
 */
#ifndef IB_CONSOLE_H
#define IB_CONSOLE_H

void con_init(void);
void con_puts(const char *s);
/** printf subset: %s %d %u %x %02x and %%. No floats, no heap. */
void con_printf(const char *fmt, ...);
/** Leave the emulator with a status (semihosting) or spin (hardware). */
void con_exit(int failed);

#endif
