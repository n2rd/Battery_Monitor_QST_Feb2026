#ifndef STATE_LOG_H
#define STATE_LOG_H

#include <stddef.h>
#include <stdint.h>

// Keeps the latest copy of one small block of data on the external flash chip.
//
// Each save goes to the next free 256-byte slot in the last 64 KB of the chip, going
// round in a circle, so a sector is erased only once every 256 saves. Records carry a
// sequence number and checksum: losing power during a save leaves the previous one.
namespace StateLog {
    static const size_t MAX_DATA = 240;

    // Copies up to max_len bytes of the newest record. Returns its length, 0 if none.
    size_t load(void* data, size_t max_len);

    bool save(const void* data, size_t len);
    void clear();
}

#endif // STATE_LOG_H
