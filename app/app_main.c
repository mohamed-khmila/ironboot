/**
 * @file app_main.c
 * @brief Demo application that cooperates with ironboot.
 *
 * What every application running under ironboot must do:
 *  1. Run its own health checks after boot (here: trivially pass).
 *  2. Call ib_confirm() once it is satisfied. If it never does (hang, crash,
 *     watchdog reset loop), the bootloader reverts after IB_MAX_TRIAL_BOOTS.
 *  3. To update: download the signed image into SECONDARY (e.g. over UART,
 *     BLE or Wi-Fi), call ib_request_update() and reset.
 */
#include <stdint.h>

#include "console.h"
#include "flash_stm32f4.h"
#include "ib/boot.h"
#include "ib/layout.h"

static const char *const k_event[] = {"none", "installed", "rejected", "reverted", "primary-restored"};

static int self_test(void)
{
    /* A real product checks its peripherals, its configuration and, ideally,
     * that it can reach the update server, so a bad image cannot confirm
     * itself into permanence. */
    return 1;
}

int main(void)
{
    con_init();
    ib_flash_t *f = stm32f4_flash();
    const ib_config_t cfg = ib_default_config();

    ib_header_t h;
    if (ib_image_read_header(f, IB_PRIMARY_ADDR, IB_SLOT_SIZE, &h) == IB_OK) {
        con_printf("app: hello from firmware v%u.%u.%u+%u\n", h.version.major, h.version.minor,
                   h.version.patch, h.version.build);
    }
    ib_record_t st;
    if (ib_get_state(f, &cfg, &st) == IB_OK) {
        con_printf("app: boot state %u, last bootloader event: %s\n", st.state,
                   k_event[st.last_event < 5u ? st.last_event : 0u]);
        if (st.state == IB_ST_TRIAL) {
            if (self_test() && ib_confirm(f, &cfg) == IB_OK) {
                con_puts("app: self-test passed, image confirmed\n");
            } else {
                con_puts("app: self-test FAILED, not confirming (bootloader will revert)\n");
            }
        }
    }
    con_puts("app: running\n");
    con_exit(0);
    return 0;
}
