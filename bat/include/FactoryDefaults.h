#ifndef FACTORY_DEFAULTS_H
#define FACTORY_DEFAULTS_H

// Factory defaults. NOT meant to be edited: put your own values in UserConfig.h.
// "reset factory" on the BLE terminal restores exactly these values.

// Identity
#define FACTORY_BAT_NAME              "WTST"   // 1-15 characters; BLE name shows "FG" + first 5
#define FACTORY_DESCRIPTION           "Test"   // up to 180 characters
#define FACTORY_PIN                   1234     // 4-6 digits

// Capacity and current sensing
#define FACTORY_RATED_AH              20.0f
#define FACTORY_I_QUIT_AMPS           0.010f   // below this the battery counts as resting
#define FACTORY_MAX_CURRENT_AMPS      10.0f    // ina228 breakout board default limit
#define FACTORY_SHUNT_OHMS            0.015f   // ina228 adafruit board value, 15 milliohms

// Timing (seconds)
#define FACTORY_WAKE_SEC              10
#define FACTORY_STARTUP_WAKE_SEC      300      // stay awake this long after power-on
#define FACTORY_RELAX_WINDOW_SEC      3600     // rest needed before voltage is trusted
#define FACTORY_RELAX_SAMPLES         60       // measurements per relaxation window

// Ends of the SOC range. Must map outside the flat part of the table below.
#define FACTORY_HIGH_VOLTAGE          13.40f
#define FACTORY_LOW_VOLTAGE           12.80f

// Limits on provisional FCC growth, as a multiple of rated capacity
#define FACTORY_FCC_OVERSHOOT_MAX     1.3f
#define FACTORY_FCC_UNDERSHOOT_MAX    1.3f

// 1 = also learn FCC from low-to-high (charging) transitions. Right for LiFePO4;
// use 0 for lead-acid, where charging losses would inflate the result.
#define FACTORY_LEARN_ON_CHARGE       1

// Open-circuit voltage -> SOC, highest voltage first, at most 20 points
#define FACTORY_OCV_SOC_TABLE \
    {13.60f, 1.000f},         \
    {13.50f, 0.950f},         \
    {13.40f, 0.900f},         \
    {13.32f, 0.800f},         \
    {13.30f, 0.700f},         \
    {13.12f, 0.600f},         \
    {13.06f, 0.500f},         \
    {13.00f, 0.400f},         \
    {12.88f, 0.300f},         \
    {12.80f, 0.200f},         \
    {12.50f, 0.150f},         \
    {12.00f, 0.100f},         \
    {11.40f, 0.050f},         \
    {11.00f, 0.000f}

#endif // FACTORY_DEFAULTS_H
