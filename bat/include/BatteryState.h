#ifndef BATTERY_STATE_H
#define BATTERY_STATE_H

#include <stdint.h>
#include "BatteryPacket.h"

#define OCV_HISTORY_SIZE 10

struct OCVUpdateEvent {
    uint32_t timestamp;
    float    voltage;
    float    soc_before;
    float    soc_after;
    bool     is_high_end;
};

// How full the battery is, and how far that can be trusted.
//
// "raw" charge is the INA228 accumulator in mAh: positive is net discharge. It is
// never clamped or adjusted, so capacity is measured from it.
class BatteryState {
public:
    BatteryState();

    float fcc;                  // working full charge capacity (mAh), including fcc_expansion
    float fcc_expansion;        // provisional growth from over/undershoot, not a measurement
    float mAh_available;
    float mAh_used;             // mAh_used_at_reset + raw, kept within 0..fcc
    float mAh_used_at_reset;
    float mAh_past_empty;       // drawn after SOC reached 0; not in mAh_used, FCC or SOC
    float soc;                  // 0..1

    // true  = SOC was set by a full rest at one end of the range and counted since
    // false = SOC rests on a voltage estimate that may be far off
    bool state_known;

    // Last trusted end of the SOC range, the start point for measuring FCC
    bool  anchor_valid;
    bool  anchor_is_high;
    float anchor_soc;
    float anchor_raw;

    // INA228 full-scale current in force while the accumulator was counting
    float cal_max_amps;

    BatteryStatus status;
    int           relaxed_period_count;

    // Voltage-based SOC corrections (circular, newest at ocv_history_head)
    OCVUpdateEvent ocv_history[OCV_HISTORY_SIZE];
    int            ocv_history_count;
    int            ocv_history_head;

    bool isRelaxed() const;

    // Everything used since full. Unlike mAh_used, keeps counting past the FCC estimate.
    float totalUsed() const { return mAh_used + mAh_past_empty; }

    // Set SOC, choosing the offset so that counting continues from raw_mAh.
    void setSoc(float new_soc, float raw_mAh);

    // SOC is no longer trustworthy: also drops the anchor, so no FCC is learned across it.
    void markUnknown();

    void recordOCVUpdate(uint32_t ts, float v, float soc_before, float soc_after, bool is_high_end);
};

#endif // BATTERY_STATE_H
