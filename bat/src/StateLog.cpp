#include "StateLog.h"
#include "ExternalFlash.h"
#include <string.h>

using namespace ExternalFlash;

static const uint32_t RECORD_MAGIC     = 0x474F4C46;   // "FLOG"
static const uint32_t SECTORS          = 16;
static const uint32_t SLOTS_PER_SECTOR = SECTOR_SIZE / PAGE_SIZE;
static const uint32_t SLOTS            = SECTORS * SLOTS_PER_SECTOR;

struct Record {
    uint32_t magic;
    uint32_t sequence;
    uint32_t length;
    uint32_t checksum;      // of sequence, length and data
    uint8_t  data[StateLog::MAX_DATA];
};
static_assert(sizeof(Record) == PAGE_SIZE, "a record must fill exactly one page");

static bool     s_scanned  = false;
static uint32_t s_sequence = 0;     // of the newest record, 0 if there is none
static uint32_t s_slot     = 0;     // where the newest record is

static uint32_t slotAddress(uint32_t slot) {
    return ExternalFlash::size() - SECTORS * SECTOR_SIZE + slot * PAGE_SIZE;
}

static uint32_t crc32(uint32_t crc, const uint8_t* p, size_t len) {
    crc = ~crc;
    while (len--) {
        crc ^= *p++;
        for (int i = 0; i < 8; i++) crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1)));
    }
    return ~crc;
}

static uint32_t recordChecksum(const Record& r) {
    uint32_t crc = crc32(0, (const uint8_t*)&r.sequence, sizeof(r.sequence));
    crc = crc32(crc, (const uint8_t*)&r.length, sizeof(r.length));
    return crc32(crc, r.data, sizeof(r.data));
}

static bool readRecord(uint32_t slot, Record& r) {
    return read(slotAddress(slot), &r, sizeof(r)) && r.magic == RECORD_MAGIC &&
           r.length <= sizeof(r.data) && r.checksum == recordChecksum(r);
}

// Find the newest record. Leaves it in r and returns true if there is one.
static bool scan(Record& r) {
    s_sequence = 0;
    for (uint32_t slot = 0; slot < SLOTS; slot++) {
        if (readRecord(slot, r) && r.sequence > s_sequence) {
            s_sequence = r.sequence;
            s_slot     = slot;
        }
    }
    s_scanned = true;
    return s_sequence > 0 && readRecord(s_slot, r);
}

static bool isBlank(uint32_t slot, Record& r) {
    if (!read(slotAddress(slot), &r, sizeof(r))) return false;
    const uint8_t* p = (const uint8_t*)&r;
    for (size_t i = 0; i < sizeof(r); i++) if (p[i] != 0xFF) return false;
    return true;
}

size_t StateLog::load(void* data, size_t max_len) {
    static Record r;
    size_t len = 0;
    if (begin() && scan(r)) {
        len = r.length < max_len ? r.length : max_len;
        memcpy(data, r.data, len);
    }
    end();
    return len;
}

bool StateLog::save(const void* data, size_t len) {
    static Record r, check;
    if (len > MAX_DATA) return false;

    bool ok = false;
    if (begin()) {
        if (!s_scanned) scan(check);

        memset(&r, 0, sizeof(r));
        r.magic    = RECORD_MAGIC;
        r.sequence = s_sequence + 1;
        r.length   = len;
        memcpy(r.data, data, len);
        r.checksum = recordChecksum(r);

        // Usually the next slot works first time. An interrupted save or worn spot is
        // skipped. Three sectors at most, so the newest record's own is never erased.
        uint32_t slot  = s_sequence ? (s_slot + 1) % SLOTS : 0;
        uint32_t tries = 3 * SLOTS_PER_SECTOR;
        for (; tries > 0 && !ok; tries--) {
            bool ready = slot % SLOTS_PER_SECTOR == 0 ? eraseSector(slotAddress(slot))
                                                      : isBlank(slot, check);
            ok = ready && write(slotAddress(slot), &r, sizeof(r)) &&
                 readRecord(slot, check) && memcmp(&r, &check, sizeof(r)) == 0;
            if (ok) {
                s_slot     = slot;
                s_sequence = r.sequence;
            }
            slot = (slot + 1) % SLOTS;
        }
    }
    end();
    return ok;
}

void StateLog::clear() {
    if (begin()) {
        for (uint32_t i = 0; i < SECTORS; i++) eraseSector(slotAddress(i * SLOTS_PER_SECTOR));
    }
    end();
    s_scanned = false;
}
