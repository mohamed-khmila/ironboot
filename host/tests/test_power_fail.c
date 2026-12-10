/**
 * Power-failure torture test.
 *
 * Claim under test: "whatever instant the power disappears during an update
 * or a rollback, the device always comes back up running a complete, validly
 * signed image, and the update eventually completes or cleanly reverts."
 *
 * Method: run a scenario once without faults to count its flash operations
 * N. Then for every k in [0, N) replay the scenario from scratch, cut the
 * power at operation k (leaving a torn write or a half-erased sector), power
 * back on and boot again. A second pass injects a *second* cut during the
 * recovery boot, for a sample of (k, j) pairs, because real brown-outs come in
 * bursts. After recovery we assert the invariants below.
 */
#include <stdio.h>

#include "boot_fixture.h"
#include "vtest.h"

static flash_sim_t fs;
static ib_config_t cfg;

/* Boot until a decision is reached (no further faults). */
static int boot_to_decision(ib_boot_result_t *r)
{
    for (int i = 0; i < 4; ++i) {
        if (ib_boot(&fs.iface, &cfg, r) == IB_OK) return 1;
    }
    return 0;
}

/* Invariant: we boot PRIMARY and PRIMARY is byte-identical to v1 or v2. */
static int primary_is_v1_or_v2(const ib_boot_result_t *r)
{
    if (r->decision != IB_BOOT_PRIMARY) return 0;
    if (r->primary.version.major == 1) return primary_is(&fs, g_v1, g_v1_len);
    if (r->primary.version.major == 2) return primary_is(&fs, g_v2, g_v2_len);
    return 0;
}

/* ---------------------------------------------------------------------- */
/* Scenario A: install v2 and confirm it.                                  */
/* ---------------------------------------------------------------------- */
static void scenario_update_setup(void)
{
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    fs.ops = 0;
}

static unsigned long count_ops(void (*setup)(void), int confirm)
{
    setup();
    ib_boot_result_t r;
    ib_boot(&fs.iface, &cfg, &r);
    if (confirm) ib_confirm(&fs.iface, &cfg);
    return fs.ops;
}

static void test_single_cut_during_update(void)
{
    const unsigned long n = count_ops(scenario_update_setup, 1);
    unsigned long failures = 0;
    for (unsigned long k = 0; k < n; ++k) {
        scenario_update_setup();
        flash_sim_arm_power_cut(&fs, (long)k);
        ib_boot_result_t r;
        if (ib_boot(&fs.iface, &cfg, &r) == IB_OK) {
            (void)ib_confirm(&fs.iface, &cfg); /* the cut may land in confirm */
        }
        flash_sim_power_on(&fs);

        int ok = boot_to_decision(&r) && primary_is_v1_or_v2(&r);
        /* Progress: the update must not get lost. If v2 is on trial, the
         * application confirms it now; a final boot must run confirmed v2. */
        if (ok && r.state.state == IB_ST_TRIAL) ib_confirm(&fs.iface, &cfg);
        ok = ok && boot_to_decision(&r) && r.primary.version.major == 2 && r.state.state == IB_ST_CONFIRMED;
        if (!ok) {
            failures++;
            fprintf(stderr, "  update: cut at op %lu of %lu broke an invariant\n", k, n);
        }
    }
    printf("  update: %lu cut points tested, %lu failures\n", n, failures);
    CHECK(n > 10);
    CHECK(failures == 0);
}

/* ---------------------------------------------------------------------- */
/* Scenario B: v2 is installed but never confirmed -> automatic revert.    */
/* ---------------------------------------------------------------------- */
static void scenario_revert_setup(void)
{
    fixture_device(&fs);
    fixture_stage(&fs, g_v2, g_v2_len);
    ib_boot_result_t r;
    for (unsigned i = 0; i < IB_MAX_TRIAL_BOOTS; ++i) ib_boot(&fs.iface, &cfg, &r); /* trial boots used up */
    fs.ops = 0;
}

static void test_single_cut_during_revert(void)
{
    const unsigned long n = count_ops(scenario_revert_setup, 0);
    unsigned long failures = 0;
    for (unsigned long k = 0; k < n; ++k) {
        scenario_revert_setup();
        flash_sim_arm_power_cut(&fs, (long)k);
        ib_boot_result_t r;
        (void)ib_boot(&fs.iface, &cfg, &r);
        flash_sim_power_on(&fs);
        const int ok = boot_to_decision(&r) && primary_is_v1_or_v2(&r) && r.primary.version.major == 1 &&
                       r.state.last_event == IB_EV_REVERTED;
        if (!ok) {
            failures++;
            fprintf(stderr, "  revert: cut at op %lu of %lu broke an invariant\n", k, n);
        }
    }
    printf("  revert: %lu cut points tested, %lu failures\n", n, failures);
    CHECK(n > 5);
    CHECK(failures == 0);
}

/* ---------------------------------------------------------------------- */
/* Double faults: a second cut during the recovery boot.                   */
/* ---------------------------------------------------------------------- */
static void test_double_cuts_during_update(void)
{
    const unsigned long n = count_ops(scenario_update_setup, 0);
    unsigned long tested = 0, failures = 0;
    for (unsigned long k = 0; k < n; k += 3) {
        for (unsigned long j = 0; j < 40; j += 2) {
            scenario_update_setup();
            flash_sim_arm_power_cut(&fs, (long)k);
            ib_boot_result_t r;
            (void)ib_boot(&fs.iface, &cfg, &r);
            flash_sim_power_on(&fs);
            flash_sim_arm_power_cut(&fs, (long)j); /* brown-out again while recovering */
            (void)ib_boot(&fs.iface, &cfg, &r);
            flash_sim_power_on(&fs);
            tested++;
            if (!(boot_to_decision(&r) && primary_is_v1_or_v2(&r))) {
                failures++;
                fprintf(stderr, "  double: cuts at %lu then %lu broke an invariant\n", k, j);
            }
        }
    }
    printf("  double faults: %lu (k, j) pairs tested, %lu failures\n", tested, failures);
    CHECK(failures == 0);
}

int main(void)
{
    flash_sim_init(&fs);
    cfg = ib_default_config();
    fixture_images();
    RUN(test_single_cut_during_update);
    RUN(test_single_cut_during_revert);
    RUN(test_double_cuts_during_update);
    flash_sim_free(&fs);
    return vtest_summary();
}
