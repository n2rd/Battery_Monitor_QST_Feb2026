#include "BatteryMonitor.h"
#include "BatteryConfig.h"
#include "Configuration.h"
#include "NVRAMStorage.h"
#include <math.h>

#if DEBUG > 0
  #include <Adafruit_TinyUSB.h>
#endif

extern uint32_t currentUnixTime();

// Periods shorter than this are too brief to average a current over.
static const uint32_t MIN_PERIOD_MS = 5000;

BatteryMonitor::BatteryMonitor(INA228& ina, BatteryState& state, FCCLearner& learner)
    : ina(ina)
    , state(state)
    , learner(learner)
    , voltage(0.0f)
    , current(0.0f)
    , temperature(0.0f)
    , shunt_mV(0.0f)
    , raw_mAh(0.0f)
    , period_start_raw(0.0f)
    , period_start_ms(0)
{
}

void BatteryMonitor::readSensors() {
    raw_mAh     = (float)(ina.getCharge() / 3.6);
    voltage     = ina.getBusVoltage();
    current     = ina.getCurrent();
    temperature = ina.getTemperature();
    shunt_mV    = ina.getShuntMilliVolt();
}

void BatteryMonitor::startPeriod() {
    period_start_raw = raw_mAh;
    period_start_ms  = millis();
}

void BatteryMonitor::applyCalibration() {
    float new_max = g_config.effective_max_current_amps;
    float shunt   = g_config.shunt_resistance_ohms;

    // The accumulator counts in units set by the full-scale current. If that changes,
    // read it in the old units first and move the total into our own offsets.
    if (state.cal_max_amps > 0.0f && fabsf(state.cal_max_amps - new_max) > 1e-4f * new_max) {
        ina.setMaxCurrentShunt(state.cal_max_amps, shunt);
        float counted = (float)(ina.getCharge() / 3.6);
        ina.setAccumulation(1);
        state.mAh_used_at_reset += counted;
        state.anchor_raw        -= counted;
        period_start_raw        -= counted;
        raw_mAh                 -= counted;
    }
    ina.setMaxCurrentShunt(new_max, shunt);
    state.cal_max_amps = new_max;
}

void BatteryMonitor::resume() {
    ina.begin();
    applyCalibration();
    if (ina.getMode() != INA228_MODE_CONT_TEMP_BUS_SHUNT) {
        ina.setMode(INA228_MODE_CONT_TEMP_BUS_SHUNT);
        delay(10);
    }
    readSensors();
    startPeriod();
    state.relaxed_period_count = 0;
}

void BatteryMonitor::restart(bool keep_flat_soc) {
    ina.begin();
    state.cal_max_amps = 0.0f;      // nothing counted so far is kept
    applyCalibration();
    ina.setMode(INA228_MODE_CONT_TEMP_BUS_SHUNT);
    ina.setAccumulation(1);
    delay(10);
    readSensors();

    float soc_ocv = configSocFromVoltage(g_config, voltage);
    bool  flat    = soc_ocv > OCV_FLAT_SOC_LOW && soc_ocv < OCV_FLAT_SOC_HIGH;
    float soc     = (keep_flat_soc && flat) ? state.soc : soc_ocv;

    state.markUnknown();
    state.fcc = learner.baseFCC() + state.fcc_expansion;
    state.setSoc(soc, raw_mAh);
    state.relaxed_period_count = 0;
    startPeriod();

#if DEBUG >= 1
    Serial.printf("SOC estimate %.1f%% from %s (%.3f V)\n", soc * 100.0f,
                  (keep_flat_soc && flat) ? "saved value" : "voltage", voltage);
#endif
}

void BatteryMonitor::resetHistory() {
    learner.reset();
    state = BatteryState();
    restart(false);
}

void BatteryMonitor::save(NVRAMStorage& storage, uint32_t epoch) {
    storage.saveAll(learner, state, epoch);
}

void BatteryMonitor::update() {
    readSensors();
    updateSoc();
    updateStatusAndRest();
    correctAtRest();
}

void BatteryMonitor::updateSoc() {
    float used  = state.mAh_used_at_reset + raw_mAh;
    float rated = g_config.rated_ah * 1000.0f;

    // Counted past an end of the range. If SOC is trusted and current is still flowing
    // that way, capacity must be larger than thought, so grow it provisionally.
    if (used < 0.0f) {
        float room = rated * g_config.fcc_overshoot_max_factor - state.fcc;
        if (state.state_known && current < -g_config.i_quit && room > 0.0f) {
            float grow = fminf(-used, room);
            state.fcc_expansion += grow;
            state.fcc           += grow;
        }
        // Full is full: move the offset so discharge counts down from here at once.
        used = 0.0f;
        state.mAh_used_at_reset = -raw_mAh;
        state.mAh_past_empty    = 0.0f;
    } else if (used > state.fcc) {
        float room = rated * g_config.fcc_undershoot_max_factor - state.fcc;
        if (state.state_known && current > g_config.i_quit && room > 0.0f) {
            float grow = fminf(used - state.fcc, room);
            state.fcc_expansion += grow;
            state.fcc           += grow;
        }
        state.mAh_past_empty += used - state.fcc;   // still real charge, so keep counting it
        used = state.fcc;
        state.mAh_used_at_reset = used - raw_mAh;
    }

    state.mAh_used      = used;
    state.mAh_available = state.fcc - used;
    state.soc           = state.mAh_available / state.fcc;
}

void BatteryMonitor::updateStatusAndRest() {
    // Average current over the whole period, sleep included. Uses the raw count, so
    // charging while SOC sits at 100% is not mistaken for rest.
    uint32_t elapsed_ms = millis() - period_start_ms;
    bool     full       = elapsed_ms >= MIN_PERIOD_MS;
    float    amps       = full ? (raw_mAh - period_start_raw) * 3600.0f / elapsed_ms : current;

    if      (amps < -g_config.i_quit) state.status = BATTERY_STATUS_CHARGING;
    else if (amps >  g_config.i_quit) state.status = BATTERY_STATUS_DISCHARGING;
    else                              state.status = BATTERY_STATUS_RELAXED;

    if (!full) return;
    if (state.status == BATTERY_STATUS_RELAXED) state.relaxed_period_count++;
    else                                        state.relaxed_period_count = 0;
    startPeriod();
}

// After a full rest beyond either threshold, voltage gives a trustworthy SOC.
void BatteryMonitor::correctAtRest() {
    // Once when the rest completes, then once per further window while it lasts.
    if (state.relaxed_period_count == 0 ||
        state.relaxed_period_count % g_config.relaxation_samples != 0) return;

    bool high = g_config.high_threshold_ok && voltage >= g_config.high_voltage_threshold;
    bool low  = g_config.low_threshold_ok  && voltage <= g_config.low_voltage_threshold;
    if (!high && !low) return;

    float    soc_ocv    = configSocFromVoltage(g_config, voltage);
    float    soc_before = state.soc;
    uint32_t now        = currentUnixTime();

    learner.onAnchor(state, high, soc_ocv, raw_mAh, now);   // measure before correcting
    state.setSoc(soc_ocv, raw_mAh);
    state.state_known = true;

    if (state.relaxed_period_count == g_config.relaxation_samples) {
        state.recordOCVUpdate(now, voltage, soc_before, soc_ocv, high);
    }
#if DEBUG >= 1
    Serial.printf("%s end: %.3f V, SOC %.1f%% -> %.1f%%\n", high ? "High" : "Low",
                  voltage, soc_before * 100.0f, soc_ocv * 100.0f);
#endif
}
