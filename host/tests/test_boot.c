/* The boot state machine, scenario by scenario. */
#include "boot_fixture.h"
#include "vtest.h"

static flash_sim_t fs;
static ib_config_t cfg;

static ib_boot_result_t boot(void)
{
    ib_boot_result_t r;
    CHECK(ib_boot(&fs.iface, &cfg, &r) == IB_OK);
    return r;
}

static void test_plain_boot_writes_nothing(void)
{
    fixture_device(&fs);
    const ib_boot_result_t r = boot();
    CHECK(r.decision == IB_BOOT_PRIMARY);
    CHECK(r.primary.version.major == 1);
    CHECK(fs.ops == 0); /* zero flash wear on a normal power-up */
}

static void test_happy_path_update(void)
{
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    ib_boot_result_t r = boot();
    CHECK(r.decision == IB_BOOT_PRIMARY && r.primary.version.major == 2);
    CHECK(r.state.state == IB_ST_TRIAL && r.state.attempts == 1);
    CHECK(primary_is(&fs, g_v2, g_v2_len));
    CHECK(memcmp(flash_sim_ptr(&fs, IB_BACKUP_ADDR), g_v1, g_v1_len) == 0);

    CHECK(ib_confirm(&fs.iface, &cfg) == IB_OK); /* the app is happy */
    ib_record_t st;
    ib_get_state(&fs.iface, &cfg, &st);
    CHECK(st.state == IB_ST_CONFIRMED && st.last_event == IB_EV_INSTALLED);
    CHECK(st.security_counter == 2 && st.version_build == 200);
    r = boot();
    CHECK(r.primary.version.major == 2 && r.state.state == IB_ST_CONFIRMED);
}

static void test_unconfirmed_image_is_reverted(void)
{
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    for (unsigned i = 1; i <= IB_MAX_TRIAL_BOOTS; ++i) {
        const ib_boot_result_t r = boot(); /* v2 boots, hangs, watchdog resets */
        CHECK(r.primary.version.major == 2 && r.state.attempts == i);
    }
    const ib_boot_result_t r = boot();
    CHECK(r.primary.version.major == 1);
    CHECK(r.state.state == IB_ST_CONFIRMED && r.state.last_event == IB_EV_REVERTED);
    CHECK(r.state.security_counter == 0); /* floor did not move: v2 never confirmed */
    CHECK(primary_is(&fs, g_v1, g_v1_len));
}

static void test_badly_signed_update_is_rejected(void)
{
    static uint8_t evil[IB_SLOT_SIZE];
    const uint32_t n = build_image(evil, 5000, 9, 9, 999, 99, k_attacker_seed);
    fixture_device(&fs);
    fixture_stage(&fs, evil, n);
    const ib_boot_result_t r = boot();
    CHECK(r.primary.version.major == 1);
    CHECK(r.state.state == IB_ST_CONFIRMED && r.state.last_event == IB_EV_REJECTED);
    CHECK(primary_is(&fs, g_v1, g_v1_len)); /* the bootloader never touched PRIMARY */
}

static void test_downgrade_is_rejected_after_confirm(void)
{
    static uint8_t old[IB_SLOT_SIZE];
    const uint32_t n = build_image(old, 6000, 1, 9, 150, 1, k_dev_seed); /* counter 1 */
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    boot();
    ib_confirm(&fs.iface, &cfg); /* floor is now 2 */
    fixture_stage(&fs, old, n);
    const ib_boot_result_t r = boot();
    CHECK(r.primary.version.major == 2 && r.state.last_event == IB_EV_REJECTED);
}

static void test_corrupt_primary_restored_from_backup(void)
{
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    boot();
    ib_confirm(&fs.iface, &cfg); /* backup now holds v1, counter floor 2 */

    /* Make the backup a valid counter-2 image first: confirm another update. */
    static uint8_t v3[IB_SLOT_SIZE];
    const uint32_t n3 = build_image(v3, 9000, 3, 0, 300, 2, k_dev_seed);
    fixture_stage(&fs, v3, n3);
    boot();
    ib_confirm(&fs.iface, &cfg); /* backup = v2 (counter 2), primary = v3 */

    *flash_sim_ptr(&fs, IB_PRIMARY_ADDR + IB_HEADER_SIZE + 100) ^= 0xFF; /* bit rot */
    const ib_boot_result_t r = boot();
    CHECK(r.decision == IB_BOOT_PRIMARY && r.primary.version.major == 2);
    CHECK(r.state.last_event == IB_EV_PRIMARY_RESTORED);
}

static void test_no_valid_image_enters_recovery(void)
{
    flash_sim_free(&fs);
    flash_sim_init(&fs);
    const ib_boot_result_t r = boot();
    CHECK(r.decision == IB_BOOT_RECOVERY);
}

static void test_update_request_rules(void)
{
    fixture_device(&fs);
    CHECK(ib_confirm(&fs.iface, &cfg) == IB_OK); /* confirming when nothing is on trial: no-op */
    CHECK(fs.ops == 0);
    fixture_stage(&fs, g_v2, g_v2_len);
    CHECK(ib_request_update(&fs.iface, &cfg) == IB_ERR_ARG); /* already pending */
}

int main(void)
{
    flash_sim_init(&fs);
    cfg = ib_default_config();
    fixture_images();
    RUN(test_plain_boot_writes_nothing);
    RUN(test_happy_path_update);
    RUN(test_unconfirmed_image_is_reverted);
    RUN(test_badly_signed_update_is_rejected);
    RUN(test_downgrade_is_rejected_after_confirm);
    RUN(test_corrupt_primary_restored_from_backup);
    RUN(test_no_valid_image_enters_recovery);
    RUN(test_update_request_rules);
    flash_sim_free(&fs);
    return vtest_summary();
}
