#include "BatteryState.h"
#include "BatteryConfig.h"
#include <string.h>

BatteryState::BatteryState()
    : fcc(0.0f)
    , fcc_expansion(0.0f)
    , mAh_available(0.0f)
    , mAh_used(0.0f)
    , mAh_used_at_reset(0.0f)
    , mAh_past_empty(0.0f)
    , soc(0.0f)
    , state_known(false)
    , anchor_valid(false)
    , anchor_is_high(false)
    , anchor_soc(0.0f)
    , anchor_raw(0.0f)
    , cal_max_amps(0.0f)
    , status(BATTERY_STATUS_RELAXED)
    , relaxed_period_count(0)
    , ocv_history_count(0)
    , ocv_history_head(-1)
{
    memset(ocv_history, 0, sizeof(ocv_history));
}

bool BatteryState::isRelaxed() const {
    return relaxed_period_count >= g_config.relaxation_samples;
}

void BatteryState::setSoc(float new_soc, float raw_mAh) {
    soc               = new_soc;
    mAh_available     = soc * fcc;
    mAh_used          = fcc - mAh_available;
    mAh_used_at_reset = mAh_used - raw_mAh;
    mAh_past_empty    = 0.0f;
}

void BatteryState::markUnknown() {
    state_known  = false;
    anchor_valid = false;
}

void BatteryState::recordOCVUpdate(uint32_t ts, float v, float soc_before, float soc_after, bool is_high_end) {
    ocv_history_head = (ocv_history_head + 1) % OCV_HISTORY_SIZE;
    ocv_history[ocv_history_head] = { ts, v, soc_before, soc_after, is_high_end };
    if (ocv_history_count < OCV_HISTORY_SIZE) ocv_history_count++;
}
