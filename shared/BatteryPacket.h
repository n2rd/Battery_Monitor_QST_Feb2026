#ifndef BATTERY_PACKET_H
#define BATTERY_PACKET_H

// BLE advertising packet shared by the gauge (bat) and the displays (mon).
// Both projects include this one file, so reflash both sides if it changes.

#include <stdint.h>

#define BATTERY_COMPANY_ID     0x0059   // Nordic Semiconductor
#define BATTERY_NAME_PREFIX    "FG"     // every gauge name starts with this
#define BATTERY_PACKET_VERSION 3002

enum BatteryStatus : uint8_t {
    BATTERY_STATUS_CHARGING    = 0,
    BATTERY_STATUS_DISCHARGING = 1,
    BATTERY_STATUS_RELAXED     = 2
};

// The status byte carries BatteryStatus in the low bits plus this flag, which is
// set while SOC is only an estimate (the gauge's state_known is false).
#define BATTERY_STATUS_MASK    0x7F
#define BATTERY_SOC_ESTIMATED  0x80

struct __attribute__((packed)) BatteryPacket {
    uint16_t manufacturer;   // BATTERY_COMPANY_ID
    uint16_t voltage_mv;     // millivolts
    int16_t  temp_tenths;    // tenths of a degree C (234 = 23.4 C)
    uint16_t ah_hundredths;  // available charge, 0.01 Ah units (max 655.35 Ah)
    uint16_t ah_used_hundredths; // charge used since full, 0.01 Ah units; can exceed FCC
    uint8_t  soc_percent;    // 0-100
    uint32_t timestamp;      // Unix seconds, from the gauge's clock
    uint8_t  status;         // BatteryStatus | BATTERY_SOC_ESTIMATED
};

// flags (3) + this (2 + 16) + 7-character name (2 + 7) = 30 of 31 bytes
static_assert(sizeof(BatteryPacket) == 16, "BatteryPacket must be 16 bytes");

#endif // BATTERY_PACKET_H
