/**
 * @file regs.h
 * @brief The handful of STM32F4 / Cortex-M4 registers ironboot touches,
 *        written out by hand from the reference manual (RM0383 / RM0090).
 *
 * A bootloader should depend on as little as possible; pulling in the full
 * vendor HAL for four peripherals would triple its size and its attack
 * surface. Addresses and bit positions are documented inline.
 */
#ifndef IB_REGS_H
#define IB_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* ---- Embedded flash interface (RM0383 section 3.8) ----------------------- */
#define FLASH_BASE_R     0x40023C00u
#define FLASH_ACR        REG32(FLASH_BASE_R + 0x00u)
#define FLASH_KEYR       REG32(FLASH_BASE_R + 0x04u)
#define FLASH_SR         REG32(FLASH_BASE_R + 0x0Cu)
#define FLASH_CR         REG32(FLASH_BASE_R + 0x10u)
#define FLASH_KEY1       0x45670123u
#define FLASH_KEY2       0xCDEF89ABu
#define FLASH_SR_EOP     (1u << 0)
#define FLASH_SR_OPERR   (1u << 1)
#define FLASH_SR_WRPERR  (1u << 4)
#define FLASH_SR_PGAERR  (1u << 5)
#define FLASH_SR_PGPERR  (1u << 6)
#define FLASH_SR_PGSERR  (1u << 7)
#define FLASH_SR_BSY     (1u << 16)
#define FLASH_SR_ERRORS  (FLASH_SR_OPERR | FLASH_SR_WRPERR | FLASH_SR_PGAERR | FLASH_SR_PGPERR | FLASH_SR_PGSERR)
#define FLASH_CR_PG      (1u << 0)
#define FLASH_CR_SER     (1u << 1)
#define FLASH_CR_SNB_POS 3u
#define FLASH_CR_PSIZE32 (2u << 8)  /* x32 parallelism: 2.7-3.6 V supply */
#define FLASH_CR_STRT    (1u << 16)
#define FLASH_CR_LOCK    (1u << 31)
#define FLASH_ACR_DCEN   (1u << 10)
#define FLASH_ACR_DCRST  (1u << 12)

/* ---- RCC, GPIOA, USART2 (console on Nucleo boards: PA2 = TX) ------------- */
#define RCC_AHB1ENR      REG32(0x40023830u)
#define RCC_APB1ENR      REG32(0x40023840u)
#define GPIOA_MODER      REG32(0x40020000u)
#define GPIOA_AFRL       REG32(0x40020020u)
#define USART2_SR        REG32(0x40004400u)
#define USART2_DR        REG32(0x40004404u)
#define USART2_BRR       REG32(0x40004408u)
#define USART2_CR1       REG32(0x4000440Cu)

/* ---- Cortex-M4 system control -------------------------------------------- */
#define SCB_VTOR         REG32(0xE000ED08u)
#define SCB_AIRCR        REG32(0xE000ED0Cu)
#define SYST_CSR         REG32(0xE000E010u)
#define NVIC_ICER0       REG32(0xE000E180u)
#define NVIC_ICPR0       REG32(0xE000E280u)

#endif
