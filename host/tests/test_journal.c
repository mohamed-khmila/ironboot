/* Journal: persistence, ordering, compaction and resistance to torn writes. */
#include <string.h>

#include "flash_sim.h"
#include "ib/journal.h"
#include "ib/layout.h"
#include "vtest.h"

static flash_sim_t fs;

static ib_err_t open_j(ib_journal_t *j)
{
    return ib_journal_open(j, &fs.iface, IB_JOURNAL_A_ADDR, IB_JOURNAL_B_ADDR, IB_JOURNAL_A_SIZE);
}

static ib_record_t rec(ib_state_t st, uint32_t counter)
{
    ib_record_t r = {.state = (uint8_t)st, .security_counter = counter};
    return r;
}

static void fresh(void) { flash_sim_free(&fs); flash_sim_init(&fs); }

static void test_crc32_known_vector(void)
{
    CHECK(ib_crc32("123456789", 9) == 0xCBF43926u); /* the standard check value */
}

static void test_empty_journal_has_no_record_and_open_never_writes(void)
{
    fresh();
    ib_journal_t j;
    CHECK(open_j(&j) == IB_OK);
    CHECK(!j.has_record);
    CHECK(fs.ops == 0);
}

static void test_append_and_reopen(void)
{
    fresh();
    ib_journal_t j;
    open_j(&j);
    for (uint32_t i = 0; i < 5; ++i) {
        ib_record_t r = rec(IB_ST_PENDING, i);
        CHECK(ib_journal_append(&j, &r) == IB_OK);
    }
    ib_journal_t k;
    CHECK(open_j(&k) == IB_OK);
    CHECK(k.has_record && k.current.seq == 5 && k.current.security_counter == 4);
}

static void test_compaction_switches_sector(void)
{
    fresh();
    ib_journal_t j;
    open_j(&j);
    const uint32_t per_sector = IB_JOURNAL_A_SIZE / IB_RECORD_SIZE;
    for (uint32_t i = 0; i < per_sector + 3; ++i) {
        ib_record_t r = rec(IB_ST_CONFIRMED, i);
        CHECK(ib_journal_append(&j, &r) == IB_OK);
    }
    CHECK(j.active == 1);
    ib_journal_t k;
    open_j(&k);
    CHECK(k.active == 1 && k.current.security_counter == per_sector + 2);
    /* Fill sector B too: compaction goes back to A. */
    for (uint32_t i = 0; i < per_sector; ++i) {
        ib_record_t r = rec(IB_ST_CONFIRMED, 1000 + i);
        ib_journal_append(&j, &r);
    }
    open_j(&k);
    CHECK(k.active == 0 && k.current.security_counter == 1000 + per_sector - 1);
}

static void test_torn_record_is_ignored(void)
{
    fresh();
    ib_journal_t j;
    open_j(&j);
    ib_record_t a = rec(IB_ST_CONFIRMED, 1), b = rec(IB_ST_PENDING, 2);
    ib_journal_append(&j, &a);
    flash_sim_arm_power_cut(&fs, 0);
    CHECK(ib_journal_append(&j, &b) == IB_ERR_POWER); /* half of the record lands */
    flash_sim_power_on(&fs);
    ib_journal_t k;
    open_j(&k);
    CHECK(k.current.state == IB_ST_CONFIRMED && k.current.security_counter == 1);
    /* The next append must skip the torn slot, not try to overwrite it. */
    CHECK(ib_journal_append(&k, &b) == IB_OK);
    ib_journal_t m;
    open_j(&m);
    CHECK(m.current.state == IB_ST_PENDING && m.current.seq == 2);
}

static void test_bit_rot_falls_back_to_previous_record(void)
{
    fresh();
    ib_journal_t j;
    open_j(&j);
    ib_record_t a = rec(IB_ST_CONFIRMED, 7), b = rec(IB_ST_TRIAL, 8);
    ib_journal_append(&j, &a);
    ib_journal_append(&j, &b);
    *flash_sim_ptr(&fs, IB_JOURNAL_A_ADDR + IB_RECORD_SIZE + 12) ^= 0x10; /* corrupt record 2 */
    ib_journal_t k;
    open_j(&k);
    CHECK(k.current.seq == 1 && k.current.security_counter == 7);
}

static void test_power_cut_during_compaction_erase(void)
{
    fresh();
    ib_journal_t j;
    open_j(&j);
    const uint32_t per_sector = IB_JOURNAL_A_SIZE / IB_RECORD_SIZE;
    for (uint32_t i = 0; i < per_sector; ++i) {
        ib_record_t r = rec(IB_ST_CONFIRMED, i);
        ib_journal_append(&j, &r);
    }
    ib_record_t next = rec(IB_ST_PENDING, 999);
    flash_sim_arm_power_cut(&fs, 0); /* cut during the erase of sector B */
    CHECK(ib_journal_append(&j, &next) == IB_ERR_POWER);
    flash_sim_power_on(&fs);
    ib_journal_t k;
    open_j(&k);
    CHECK(k.active == 0 && k.current.security_counter == per_sector - 1);
    CHECK(ib_journal_append(&k, &next) == IB_OK);
    open_j(&k);
    CHECK(k.current.state == IB_ST_PENDING && k.active == 1);
}

int main(void)
{
    flash_sim_init(&fs);
    RUN(test_crc32_known_vector);
    RUN(test_empty_journal_has_no_record_and_open_never_writes);
    RUN(test_append_and_reopen);
    RUN(test_compaction_switches_sector);
    RUN(test_torn_record_is_ignored);
    RUN(test_bit_rot_falls_back_to_previous_record);
    RUN(test_power_cut_during_compaction_erase);
    flash_sim_free(&fs);
    return vtest_summary();
}
