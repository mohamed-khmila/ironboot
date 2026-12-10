/**
 * @file boot.c
 * @brief Implementation of the boot state machine (see boot.h).
 */
#include "ib/boot.h"

#include <string.h>

#include "ib/layout.h"

ib_config_t ib_default_config(void)
{
    const ib_config_t c = {
        .primary = IB_PRIMARY_ADDR,
        .secondary = IB_SECONDARY_ADDR,
        .backup = IB_BACKUP_ADDR,
        .slot_size = IB_SLOT_SIZE,
        .journal_a = IB_JOURNAL_A_ADDR,
        .journal_b = IB_JOURNAL_B_ADDR,
        .journal_size = IB_JOURNAL_A_SIZE,
        .max_trial_boots = IB_MAX_TRIAL_BOOTS,
    };
    return c;
}

ib_err_t ib_copy_slot(ib_flash_t *f, uint32_t src, uint32_t dst, uint32_t size)
{
    /* Erase every sector of the destination range. */
    for (uint32_t off = 0; off < size;) {
        const uint32_t ss = f->sector_size(f, dst + off);
        if (ss == 0u) {
            return IB_ERR_ARG;
        }
        const ib_err_t err = f->erase_sector(f, dst + off);
        if (err != IB_OK) {
            return err;
        }
        off += ss;
    }
    /* Program and verify in 256-byte chunks. Trailing 0xFF chunks are
     * skipped: they are already in the erased state, and on a 128 KB slot
     * holding a 20 KB image this saves ~80 % of the programming time. */
    uint8_t buf[256], chk[256];
    for (uint32_t off = 0; off < size; off += sizeof(buf)) {
        ib_err_t err = f->read(f, src + off, buf, sizeof(buf));
        if (err != IB_OK) {
            return err;
        }
        int blank = 1;
        for (unsigned i = 0; i < sizeof(buf); ++i) {
            if (buf[i] != 0xFFu) {
                blank = 0;
                break;
            }
        }
        if (blank) {
            continue;
        }
        err = f->program(f, dst + off, buf, sizeof(buf));
        if (err != IB_OK) {
            return err;
        }
        err = f->read(f, dst + off, chk, sizeof(chk));
        if (err != IB_OK) {
            return err;
        }
        if (memcmp(buf, chk, sizeof(buf)) != 0) {
            return IB_ERR_FLASH;
        }
    }
    return IB_OK;
}

static ib_err_t set_state(ib_journal_t *j, ib_state_t st, uint8_t attempts, ib_event_t ev, uint32_t counter,
                          uint32_t build)
{
    const ib_record_t r = {
        .state = (uint8_t)st,
        .attempts = attempts,
        .last_event = (uint8_t)ev,
        .security_counter = counter,
        .version_build = build,
    };
    return ib_journal_append(j, &r);
}

static ib_err_t open_journal(ib_journal_t *j, ib_flash_t *f, const ib_config_t *c)
{
    const ib_err_t err = ib_journal_open(j, f, c->journal_a, c->journal_b, c->journal_size);
    if (err == IB_OK && !j->has_record) {
        /* Virgin device: behave as CONFIRMED with counter 0, write nothing. */
        memset(&j->current, 0, sizeof(j->current));
        j->current.state = IB_ST_CONFIRMED;
    }
    return err;
}

ib_err_t ib_boot(ib_flash_t *f, const ib_config_t *c, ib_boot_result_t *out)
{
    if (f == NULL || c == NULL || out == NULL) {
        return IB_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    ib_journal_t j;
    ib_err_t err = open_journal(&j, f, c);
    if (err != IB_OK) {
        return err;
    }

    /* Each iteration performs at most one step and records it. The bound
     * guarantees termination even if the journal were somehow inconsistent. */
    for (int guard = 0; guard < 16; ++guard) {
        const ib_record_t cur = j.current;
        ib_header_t h;

        switch ((ib_state_t)cur.state) {
        case IB_ST_PENDING:
            err = ib_image_verify(f, c->secondary, c->slot_size, cur.security_counter, &h);
            if (err == IB_ERR_POWER) return err;
            if (err != IB_OK) {
                err = set_state(&j, IB_ST_CONFIRMED, 0, IB_EV_REJECTED, cur.security_counter, cur.version_build);
            } else {
                err = set_state(&j, IB_ST_BACKUP, 0, IB_EV_NONE, cur.security_counter, cur.version_build);
            }
            break;

        case IB_ST_BACKUP:
            err = ib_copy_slot(f, c->primary, c->backup, c->slot_size);
            if (err == IB_OK) {
                err = set_state(&j, IB_ST_INSTALL, 0, IB_EV_NONE, cur.security_counter, cur.version_build);
            }
            break;

        case IB_ST_INSTALL:
            err = ib_copy_slot(f, c->secondary, c->primary, c->slot_size);
            if (err == IB_OK) {
                err = set_state(&j, IB_ST_TRIAL, 0, IB_EV_NONE, cur.security_counter, cur.version_build);
            }
            break;

        case IB_ST_TRIAL:
            if (cur.attempts >= c->max_trial_boots) {
                err = set_state(&j, IB_ST_REVERT, cur.attempts, IB_EV_NONE, cur.security_counter,
                                cur.version_build);
                break;
            }
            err = ib_image_verify(f, c->primary, c->slot_size, cur.security_counter, &h);
            if (err == IB_ERR_POWER) return err;
            if (err != IB_OK) {
                err = set_state(&j, IB_ST_REVERT, cur.attempts, IB_EV_NONE, cur.security_counter,
                                cur.version_build);
                break;
            }
            /* Count this boot *before* handing over: if the new image hangs
             * or crashes, the attempt is already on record. */
            err = set_state(&j, IB_ST_TRIAL, (uint8_t)(cur.attempts + 1u), IB_EV_NONE, cur.security_counter,
                            cur.version_build);
            if (err != IB_OK) return err;
            out->decision = IB_BOOT_PRIMARY;
            out->primary = h;
            out->state = j.current;
            return IB_OK;

        case IB_ST_REVERT:
            err = ib_copy_slot(f, c->backup, c->primary, c->slot_size);
            if (err == IB_OK) {
                const ib_event_t ev = (cur.attempts > 0u) ? IB_EV_REVERTED : IB_EV_PRIMARY_RESTORED;
                err = set_state(&j, IB_ST_CONFIRMED, 0, ev, cur.security_counter, cur.version_build);
            }
            break;

        case IB_ST_CONFIRMED:
        default:
            err = ib_image_verify(f, c->primary, c->slot_size, cur.security_counter, &h);
            if (err == IB_ERR_POWER) return err;
            if (err == IB_OK) {
                out->decision = IB_BOOT_PRIMARY;
                out->primary = h;
                out->state = cur;
                return IB_OK;
            }
            /* Primary is corrupt (bit rot, interrupted debugger flash...).
             * Restore from backup if the backup is a valid image. */
            err = ib_image_verify(f, c->backup, c->slot_size, cur.security_counter, NULL);
            if (err == IB_ERR_POWER) return err;
            if (err == IB_OK) {
                err = set_state(&j, IB_ST_REVERT, 0, IB_EV_NONE, cur.security_counter, cur.version_build);
                break;
            }
            out->decision = IB_BOOT_RECOVERY;
            out->state = cur;
            return IB_OK;
        }
        if (err != IB_OK) {
            return err;
        }
    }
    out->decision = IB_BOOT_RECOVERY;
    out->state = j.current;
    return IB_OK;
}

ib_err_t ib_request_update(ib_flash_t *f, const ib_config_t *c)
{
    ib_journal_t j;
    ib_err_t err = open_journal(&j, f, c);
    if (err != IB_OK) return err;
    if (j.current.state != IB_ST_CONFIRMED) {
        return IB_ERR_ARG; /* an update or trial is already in progress */
    }
    return set_state(&j, IB_ST_PENDING, 0, IB_EV_NONE, j.current.security_counter, j.current.version_build);
}

ib_err_t ib_confirm(ib_flash_t *f, const ib_config_t *c)
{
    ib_journal_t j;
    ib_err_t err = open_journal(&j, f, c);
    if (err != IB_OK) return err;
    if (j.current.state != IB_ST_TRIAL) {
        return IB_OK;
    }
    ib_header_t h;
    err = ib_image_read_header(f, c->primary, c->slot_size, &h);
    if (err != IB_OK) return err;
    /* Confirming is the moment the anti-rollback floor moves up: from now on
     * no image older than this one's security epoch will ever be accepted. */
    const uint32_t counter =
        (h.security_counter > j.current.security_counter) ? h.security_counter : j.current.security_counter;
    return set_state(&j, IB_ST_CONFIRMED, 0, IB_EV_INSTALLED, counter, h.version.build);
}

ib_err_t ib_get_state(ib_flash_t *f, const ib_config_t *c, ib_record_t *out)
{
    ib_journal_t j;
    const ib_err_t err = open_journal(&j, f, c);
    if (err == IB_OK && out != NULL) *out = j.current;
    return err;
}
