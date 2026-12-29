#ifndef NVRAM_STORAGE_H
#define NVRAM_STORAGE_H

#include <stddef.h>
#include <stdint.h>
#include "FCCLearner.h"
#include "BatteryState.h"

// Replace a file in internal flash. Writes a temporary file and renames it, so losing
// power part-way leaves the previous contents intact.
bool flashWriteFile(const char* path, const uint8_t* data, size_t len);

// Keeps battery state, measured FCC history and the clock across resets.
//
// Saves to the external flash chip, whose slots are used in turn so that it does not
// wear out. The regular save writes only when something worth keeping has changed, or
// once an hour.
class NVRAMStorage {
public:
    // Returns true if saved data for this battery was restored. Data for a different
    // battery (rated capacity or shunt changed) is ignored.
    bool loadAll(FCCLearner& learner, BatteryState& state, uint32_t& rtcEpoch);

    void saveAll(const FCCLearner& learner, const BatteryState& state, uint32_t rtcEpoch);
    void saveIfNeeded(const FCCLearner& learner, const BatteryState& state, uint32_t rtcEpoch);

    void clear();

private:
    // What the last save held, to judge whether another is worthwhile
    bool         saved_ = false;
    uint32_t     saved_ms_ = 0;
    int          saved_fcc_index_ = 0;
    BatteryState saved_state_;
};

#endif // NVRAM_STORAGE_H
