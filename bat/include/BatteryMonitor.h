#ifndef BATTERY_MONITOR_H
#define BATTERY_MONITOR_H

#include <Arduino.h>
#include <INA228.h>
#include "BatteryState.h"
#include "FCCLearner.h"

class NVRAMStorage;

class BatteryMonitor {
public:
    BatteryMonitor(INA228& ina, BatteryState& state, FCCLearner& learner);

    // Connect to the INA228 and carry on counting. Its accumulator survives an MCU reset.
    void resume();

    // Start counting afresh, with SOC estimated from voltage and marked unknown.
    // keep_flat_soc: if voltage falls in the flat region, keep the SOC already in
    // state, which is then a better guess than the voltage.
    void restart(bool keep_flat_soc);

    void resetState()   { restart(false); }
    void resetHistory();                // also forgets all FCC measurements

    // Apply g_config's current range to the INA228 without losing counted charge.
    void applyCalibration();

    void save(NVRAMStorage& storage, uint32_t epoch);

    // Take one measurement and update SOC, status, rest tracking and corrections.
    void update();

    // Read the sensor now, for display. Does not affect SOC or rest tracking.
    void refresh() { readSensors(); }

    float getVoltage()      const { return voltage; }
    float getCurrent()      const { return current; }
    float getTemperature()  const { return temperature; }
    float getShuntMilliVolts() const { return shunt_mV; }

private:
    INA228&       ina;
    BatteryState& state;
    FCCLearner&   learner;

    float voltage;
    float current;       // positive = discharging
    float temperature;
    float shunt_mV;      // measured across the shunt, independent of its configured value
    float raw_mAh;       // INA228 accumulator, positive = net discharge

    float    period_start_raw;
    uint32_t period_start_ms;

    void readSensors();
    void startPeriod();
    void updateSoc();
    void updateStatusAndRest();
    void correctAtRest();
};

#endif // BATTERY_MONITOR_H
