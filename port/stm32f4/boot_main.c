/**
 * @file boot_main.c
 * @brief ironboot entry point on STM32F4: decide, then hand over.
 */
#include <stdint.h>

#include "console.h"
#include "flash_stm32f4.h"
#include "ib/boot.h"
#include "ib/layout.h"
#include "regs.h"

static const char *const k_state[] = {"?", "CONFIRMED", "PENDING", "BACKUP", "INSTALL", "TRIAL", "REVERT"};
static const char *const k_event[] = {"none", "installed", "rejected", "reverted", "primary-restored"};

static const char *err_name(ib_err_t e)
{
    switch (e) {
    case IB_OK:           return "ok";
    case IB_ERR_FLASH:    return "flash write/verify failed";
    case IB_ERR_IMAGE:    return "no image / malformed header";
    case IB_ERR_HASH:     return "payload hash mismatch";
    case IB_ERR_SIG:      return "bad signature or untrusted key";
    case IB_ERR_ROLLBACK: return "rollback attempt (security counter too low)";
    default:              return "error";
    }
}

/* Transfer control to the application. Everything the bootloader touched
 * that could surprise the app is put back: SysTick off, interrupts masked
 * and cleared, VTOR pointing at the app's vector table, MSP reloaded. */
static void __attribute__((noreturn)) jump_to_app(uint32_t vt_addr)
{
    const uint32_t *vt = (const uint32_t *)(uintptr_t)vt_addr;
    const uint32_t sp = vt[0], pc = vt[1];

    __asm__ volatile("cpsid i" ::: "memory");
    SYST_CSR = 0;
    NVIC_ICER0 = 0xFFFFFFFFu;
    NVIC_ICPR0 = 0xFFFFFFFFu;
    SCB_VTOR = vt_addr;
    __asm__ volatile("dsb\n isb" ::: "memory");
    __asm__ volatile("msr msp, %0\n"
                     "cpsie i\n"
                     "bx %1\n" ::"r"(sp), "r"(pc) : "memory");
    __builtin_unreachable();
}

static int vector_table_sane(uint32_t vt_addr)
{
    const uint32_t *vt = (const uint32_t *)(uintptr_t)vt_addr;
    const uint32_t sp = vt[0], pc = vt[1];
    const int sp_ok = sp > 0x20000000u && sp <= 0x20020000u && (sp & 3u) == 0;
    const int pc_ok = (pc & 1u) && pc > vt_addr && pc < IB_PRIMARY_ADDR + IB_SLOT_SIZE;
    return sp_ok && pc_ok;
}

int main(void)
{
    con_init();
    con_puts("\nironboot: secure boot for STM32F4\n");

    const ib_config_t cfg = ib_default_config();
    ib_boot_result_t r;
    const ib_err_t err = ib_boot(stm32f4_flash(), &cfg, &r);
    const unsigned st = r.state.state < 7u ? r.state.state : 0u;
    const unsigned ev = r.state.last_event < 5u ? r.state.last_event : 0u;
    con_printf("ironboot: state %s (attempt %u), last event %s, rollback floor %u\n", k_state[st],
               r.state.attempts, k_event[ev], r.state.security_counter);

    if (err == IB_OK && r.decision == IB_BOOT_PRIMARY && vector_table_sane(IB_APP_ENTRY_ADDR)) {
        con_printf("ironboot: image v%u.%u.%u+%u verified (Ed25519, SHA-512), counter %u, %u bytes\n",
                   r.primary.version.major, r.primary.version.minor, r.primary.version.patch,
                   r.primary.version.build, r.primary.security_counter, r.primary.image_size);
        con_puts("ironboot: jumping to application\n");
        jump_to_app(IB_APP_ENTRY_ADDR);
    }

    /* Recovery: no trustworthy image. A product would now start a serial or
     * USB DFU loader that accepts only signed images; the demo reports and
     * stops. */
    const ib_err_t why = (err != IB_OK)
        ? err
        : ib_image_verify(stm32f4_flash(), IB_PRIMARY_ADDR, IB_SLOT_SIZE, r.state.security_counter, 0);
    con_printf("ironboot: primary rejected: %s\n", err_name(why));
    con_puts("ironboot: no valid image - RECOVERY MODE\n");
    con_exit(1);
    return 0;
}
