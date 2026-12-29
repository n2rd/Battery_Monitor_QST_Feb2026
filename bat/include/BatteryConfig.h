#ifndef BATTERY_CONFIG_H
#define BATTERY_CONFIG_H

#include <stdint.h>

#define MAX_OCV_TABLE_SIZE 20

// Between these SOCs the voltage curve is too flat for voltage to give a reliable SOC.
#define OCV_FLAT_SOC_LOW   0.20f
#define OCV_FLAT_SOC_HIGH  0.80f

struct OCV_SOC_Point {
    float voltage;
    float soc;
};

// The settings in use. Layers: FactoryDefaults.h, then UserConfig.h, then changes
// made over the BLE terminal. See configBegin().
struct BatteryConfig {
    char     bat_name[16];
    char     description[181];
    uint32_t pin;

    float rated_ah;
    float i_quit;                   // resting current threshold (A)
    float max_current_amps;
    float shunt_resistance_ohms;

    int   wake_time;                // seconds awake per cycle
    int   startup_wake_seconds;     // stay awake this long after power-on
    int   relaxation_window_seconds;
    int   relaxation_samples;

    float high_voltage_threshold;
    float low_voltage_threshold;

    float fcc_overshoot_max_factor;
    float fcc_undershoot_max_factor;
    int   learn_on_charge;

    OCV_SOC_Point ocv_soc_table[MAX_OCV_TABLE_SIZE];
    int           ocv_soc_table_size;

    // Derived by configRecalcDerived(), never stored
    int   sleep_duration;             // (window / samples) - wake_time
    float effective_max_current_amps; // limited by what the shunt can measure
    bool  high_threshold_ok;          // threshold lies outside the flat region
    bool  low_threshold_ok;
};

extern BatteryConfig g_config;

// Load the saved settings and apply any compile-time value edited since last boot.
void configBegin();

// Save g_config. Call after every change.
bool configSave();

// Restore FactoryDefaults.h and save. UserConfig.h stays ignored until edited.
void configFactoryReset();

void configRecalcDerived(BatteryConfig& cfg);

// SOC (0..1) for a resting voltage.
float configSocFromVoltage(const BatteryConfig& cfg, float voltage);

#endif // BATTERY_CONFIG_H
