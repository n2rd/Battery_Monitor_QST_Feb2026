#ifndef BATTERY_DATA_H
#define BATTERY_DATA_H

#include <Arduino.h>
#include "Configuration.h"
#include "BatteryPacket.h"

// Information about a discovered BLE device
struct BLEDeviceInfo {
  char name[32];
  uint8_t addr[6];
  int8_t rssi;
  BatteryPacket packet;
  bool hasData;
  bool stale;                  // Marked true at start of scan; cleared when device is seen this cycle
  unsigned long lastSeen;      // millis() when device was last detected (for staleness check)
  unsigned long lastScanTime;  // millis() of scan when detected (for relative time display)

  BLEDeviceInfo() : rssi(0), hasData(false), stale(false), lastSeen(0), lastScanTime(0) {
    name[0] = '\0';
    memset(addr, 0, 6);
    memset(&packet, 0, sizeof(packet));
  }

  bool matchesAddress(const uint8_t* otherAddr) const {
    return memcmp(addr, otherAddr, 6) == 0;
  }

  void updateAddress(const uint8_t* newAddr) {
    memcpy(addr, newAddr, 6);
  }

  void updateName(const char* newName) {
    strncpy(name, newName, sizeof(name) - 1);
    name[sizeof(name) - 1] = '\0';
  }

  float getVoltage_mV() const {
    return packet.voltage_mv;
  }

  uint8_t getSOC_percent() const {
    return (uint8_t)(packet.soc_percent > 100 ? 100 : packet.soc_percent);
  }

  int16_t getTemp_tenths() const {
    return packet.temp_tenths;
  }

  // Available charge in 0.01 Ah units
  uint16_t getAhHundredths() const {
    return packet.ah_hundredths;
  }

  // Charge used since full in 0.01 Ah units; can exceed the gauge's capacity estimate
  uint16_t getAhUsedHundredths() const {
    return packet.ah_used_hundredths;
  }

  uint32_t getTimestamp() const {
    return packet.timestamp;
  }

  uint8_t getStatus() const {
    return packet.status & BATTERY_STATUS_MASK;
  }

  // True while the gauge is not sure of its SOC; shown as "~52%"
  bool isSocEstimated() const {
    return packet.status & BATTERY_SOC_ESTIMATED;
  }

  const char* getStatusString() const {
    switch (getStatus()) {
      case BATTERY_STATUS_CHARGING:    return "Charging";
      case BATTERY_STATUS_DISCHARGING: return "Discharging";
      case BATTERY_STATUS_RELAXED:     return "Relaxed";
      default:                         return "Unknown";
    }
  }

  uint16_t getVersion() const {
    return BATTERY_PACKET_VERSION;
  }

  void formatVoltageString(char* buf, size_t bufSize) const {
    float voltage_v = packet.voltage_mv / 1000.0f;
    // Voltage range: 10-16V for 12V systems (using 10V-16V as general bounds)
    const float HIGH_VOLTAGE = 16.0f;
    const float LOW_VOLTAGE = 10.0f;

    if (packet.voltage_mv == 0) {
      snprintf(buf, bufSize, "--V");
    } else if (voltage_v > HIGH_VOLTAGE) {
      snprintf(buf, bufSize, ">%.2f V", HIGH_VOLTAGE);
    } else if (voltage_v < LOW_VOLTAGE) {
      snprintf(buf, bufSize, "<%.2f V", LOW_VOLTAGE);
    } else {
      snprintf(buf, bufSize, "%.2f V", voltage_v);
    }
  }
};

#endif // BATTERY_DATA_H
