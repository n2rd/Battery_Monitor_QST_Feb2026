#ifndef FCC_LEARNER_H
#define FCC_LEARNER_H

#include <stdint.h>
#include "BatteryState.h"

#define FCC_HISTORY_SIZE 10

// Measures full charge capacity (FCC) and keeps its history as a health record.
//
// One measurement is a transition between two trusted ends of the SOC range: rested
// at or above the high threshold, and rested at or below the low one. The charge
// counted between them divided by the change in SOC is the capacity.
class FCCLearner {
public:
    FCCLearner();

    float    fcc_estimates[FCC_HISTORY_SIZE];  // mAh
    uint32_t fcc_times[FCC_HISTORY_SIZE];      // Unix seconds, 0 = not known
    int      fcc_count;                        // real measurements held
    int      fcc_estimate_index;               // next slot to write

    // Average of the measurements, or the rated capacity until there is one.
    float baseFCC() const;

    bool  hasMeasurement() const { return fcc_count > 0; }
    float soh() const;                         // measured FCC / rated; only if hasMeasurement()

    // SOC is trusted right now. Measures FCC if the last anchor was at the other end,
    // then makes this the new anchor. Call before correcting state.soc.
    void onAnchor(BatteryState& state, bool is_high, float soc, float raw_mAh, uint32_t now);

    void addMeasurement(float fcc_mAh, uint32_t when);
    void reset();
};

#endif // FCC_LEARNER_H
