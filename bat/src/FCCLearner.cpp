#include "FCCLearner.h"
#include "BatteryConfig.h"
#include "Configuration.h"
#include <Arduino.h>
#include <string.h>

#if DEBUG > 0
  #include <Adafruit_TinyUSB.h>
#endif

FCCLearner::FCCLearner() {
    reset();
}

void FCCLearner::reset() {
    memset(fcc_estimates, 0, sizeof(fcc_estimates));
    memset(fcc_times, 0, sizeof(fcc_times));
    fcc_count          = 0;
    fcc_estimate_index = 0;
}

float FCCLearner::baseFCC() const {
    if (fcc_count == 0) return g_config.rated_ah * 1000.0f;
    float sum = 0.0f;
    for (int i = 0; i < fcc_count; i++) sum += fcc_estimates[i];
    return sum / fcc_count;
}

float FCCLearner::soh() const {
    return baseFCC() / (g_config.rated_ah * 1000.0f);
}

void FCCLearner::addMeasurement(float fcc_mAh, uint32_t when) {
    fcc_estimates[fcc_estimate_index] = fcc_mAh;
    fcc_times[fcc_estimate_index]     = when;
    fcc_estimate_index = (fcc_estimate_index + 1) % FCC_HISTORY_SIZE;
    if (fcc_count < FCC_HISTORY_SIZE) fcc_count++;
}

void FCCLearner::onAnchor(BatteryState& state, bool is_high, float soc, float raw_mAh, uint32_t now) {
    bool crossed = state.anchor_valid && state.anchor_is_high != is_high;

    if (crossed && (!is_high || g_config.learn_on_charge)) {
        // Both differences change sign with direction, so this works either way.
        float d_mAh = raw_mAh - state.anchor_raw;
        float d_soc = state.anchor_soc - soc;
        float fcc   = d_mAh / d_soc;

        if (fcc > 0.0f && fcc < g_config.rated_ah * 1000.0f * 2.0f) {
            addMeasurement(fcc, now);
            state.fcc_expansion = 0.0f;   // a measurement replaces the provisional growth
            state.fcc           = baseFCC();
#if DEBUG >= 1
            Serial.printf("FCC measured (%s): %.1f mAh, average %.1f mAh, SOH %.1f%%\n",
                          is_high ? "charge" : "discharge", fcc, state.fcc, soh() * 100.0f);
#endif
        }
    }

    state.anchor_valid   = true;
    state.anchor_is_high = is_high;
    state.anchor_soc     = soc;
    state.anchor_raw     = raw_mAh;
}
