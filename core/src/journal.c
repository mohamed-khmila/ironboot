/**
 * @file journal.c
 * @brief Append-only, CRC-protected, ping-pong state journal.
 *
 * On-flash record (32 bytes, little endian):
 *   0  magic u32 | 4 seq u32 | 8 state u8 | 9 attempts u8 | 10 event u8 |
 *   11 reserved u8 | 12 security_counter u32 | 16 version_build u32 |
 *   20..27 reserved (0xFF) | 28 crc32 over bytes 0..27
 */
#include "ib/journal.h"

#include <string.h>

uint32_t ib_crc32(const void *data, uint32_t len)
{
    /* Bitwise CRC-32 (IEEE 802.3, reflected). 32-byte records do not justify
     * a 1 KB lookup table in a 48 KB bootloader. */
    const uint8_t *p = data;
    uint32_t crc = 0xFFFFFFFFu;
    while (len--) {
        crc ^= *p++;
        for (int k = 0; k < 8; ++k) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}
static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void encode(const ib_record_t *r, uint8_t *b)
{
    memset(b, 0xFF, IB_RECORD_SIZE);
    put32(&b[0], IB_RECORD_MAGIC);
    put32(&b[4], r->seq);
    b[8] = r->state;
    b[9] = r->attempts;
    b[10] = r->last_event;
    b[11] = 0;
    put32(&b[12], r->security_counter);
    put32(&b[16], r->version_build);
    put32(&b[28], ib_crc32(b, 28));
}

static int is_erased(const uint8_t *b)
{
    for (unsigned i = 0; i < IB_RECORD_SIZE; ++i) {
        if (b[i] != 0xFFu) {
            return 0;
        }
    }
    return 1;
}

static int decode(const uint8_t *b, ib_record_t *r)
{
    if (get32(&b[0]) != IB_RECORD_MAGIC || get32(&b[28]) != ib_crc32(b, 28)) {
        return 0;
    }
    if (b[8] < IB_ST_CONFIRMED || b[8] > IB_ST_REVERT) {
        return 0;
    }
    r->seq = get32(&b[4]);
    r->state = b[8];
    r->attempts = b[9];
    r->last_event = b[10];
    r->reserved = 0;
    r->security_counter = get32(&b[12]);
    r->version_build = get32(&b[16]);
    return 1;
}

/* Scan one sector. Returns the best record and the first offset after the
 * last non-erased slot (a torn record still occupies its slot). */
static ib_err_t scan(ib_journal_t *j, int s, int *found, ib_record_t *best, uint32_t *next)
{
    uint8_t b[IB_RECORD_SIZE];
    *found = 0;
    *next = 0;
    for (uint32_t off = 0; off + IB_RECORD_SIZE <= j->sector_size; off += IB_RECORD_SIZE) {
        const ib_err_t err = j->flash->read(j->flash, j->sector_addr[s] + off, b, sizeof(b));
        if (err != IB_OK) {
            return err;
        }
        if (is_erased(b)) {
            continue;
        }
        *next = off + IB_RECORD_SIZE;
        ib_record_t r;
        if (decode(b, &r) && (!*found || r.seq > best->seq)) {
            *best = r;
            *found = 1;
        }
    }
    return IB_OK;
}

ib_err_t ib_journal_open(ib_journal_t *j, ib_flash_t *f, uint32_t sector_a, uint32_t sector_b,
                         uint32_t sector_size)
{
    if (j == NULL || f == NULL || sector_size < 2u * IB_RECORD_SIZE) {
        return IB_ERR_ARG;
    }
    memset(j, 0, sizeof(*j));
    j->flash = f;
    j->sector_addr[0] = sector_a;
    j->sector_addr[1] = sector_b;
    j->sector_size = sector_size;

    int found[2];
    ib_record_t best[2];
    uint32_t next[2];
    for (int s = 0; s < 2; ++s) {
        const ib_err_t err = scan(j, s, &found[s], &best[s], &next[s]);
        if (err != IB_OK) {
            return err;
        }
    }
    if (found[0] || found[1]) {
        const int s = (!found[1] || (found[0] && best[0].seq > best[1].seq)) ? 0 : 1;
        j->active = s;
        j->current = best[s];
        j->next_offset = next[s];
        j->has_record = true;
    } else {
        /* Factory state: no record yet. Nothing is written until the state
         * actually changes, so a plain boot causes zero flash wear. */
        j->active = 0;
        j->next_offset = next[0];
        j->has_record = false;
    }
    return IB_OK;
}

static ib_err_t write_record(ib_journal_t *j, int s, uint32_t off, const ib_record_t *r)
{
    uint8_t b[IB_RECORD_SIZE];
    encode(r, b);
    ib_err_t err = j->flash->program(j->flash, j->sector_addr[s] + off, b, sizeof(b));
    if (err != IB_OK) {
        return err;
    }
    /* Read back: on real hardware a marginal cell can program "successfully"
     * and still read wrong. Never let the RAM state get ahead of the flash. */
    uint8_t v[IB_RECORD_SIZE];
    err = j->flash->read(j->flash, j->sector_addr[s] + off, v, sizeof(v));
    if (err != IB_OK) {
        return err;
    }
    return memcmp(b, v, sizeof(b)) == 0 ? IB_OK : IB_ERR_FLASH;
}

ib_err_t ib_journal_append(ib_journal_t *j, const ib_record_t *rec)
{
    if (j == NULL || rec == NULL) {
        return IB_ERR_ARG;
    }
    ib_record_t r = *rec;
    r.seq = j->has_record ? j->current.seq + 1u : 1u;

    if (j->next_offset + IB_RECORD_SIZE > j->sector_size) {
        /* Compaction: the other sector holds only older records. */
        const int other = 1 - j->active;
        ib_err_t err = j->flash->erase_sector(j->flash, j->sector_addr[other]);
        if (err != IB_OK) {
            return err;
        }
        err = write_record(j, other, 0, &r);
        if (err != IB_OK) {
            return err;
        }
        j->active = other;
        j->next_offset = IB_RECORD_SIZE;
    } else {
        const ib_err_t err = write_record(j, j->active, j->next_offset, &r);
        if (err != IB_OK) {
            /* The slot may hold a torn record now; skip it next time. */
            j->next_offset += IB_RECORD_SIZE;
            return err;
        }
        j->next_offset += IB_RECORD_SIZE;
    }
    j->current = r;
    j->has_record = true;
    return IB_OK;
}
