#ifndef USER_CONFIG_H
#define USER_CONFIG_H

// Your settings. Uncomment a line to override the factory default; anything left
// commented out uses FactoryDefaults.h, which also explains each value.
//
// The gauge remembers its settings in flash, and the most recent change wins:
//   - editing a value here and reflashing applies that value
//   - changing a value over the BLE terminal keeps it, even after reflashing
//   - "reset factory" ignores this file until you edit a value here again

// #define USER_BAT_NAME            "W100"
// #define USER_DESCRIPTION         "WattCycle 100 AH, port side locker"
// #define USER_PIN                 1234

// #define USER_RATED_AH            100.0f
// #define USER_I_QUIT_AMPS         0.010f
// #define USER_MAX_CURRENT_AMPS    30.0f
// #define USER_SHUNT_OHMS       0.015f

// #define USER_WAKE_SEC            10
// #define USER_STARTUP_WAKE_SEC    300
// #define USER_RELAX_WINDOW_SEC    3600
// #define USER_RELAX_SAMPLES       60

// #define USER_HIGH_VOLTAGE        13.40f
// #define USER_LOW_VOLTAGE         12.60f

// #define USER_FCC_OVERSHOOT_MAX   1.3f
// #define USER_FCC_UNDERSHOOT_MAX  1.3f
// #define USER_LEARN_ON_CHARGE     1

// #define USER_OCV_SOC_TABLE       {13.60f, 1.0f}, {13.40f, 0.9f}, {12.80f, 0.2f}, {11.00f, 0.0f}

#endif // USER_CONFIG_H
