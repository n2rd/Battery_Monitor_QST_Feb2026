#ifndef SCAN_MANAGER_H
#define SCAN_MANAGER_H

#include <Arduino.h>
#include <bluefruit.h>
#include "DeviceManager.h"
#include "Configuration.h"

// Derived timing value (in milliseconds)
#define BLE_SCAN_DURATION (SCAN_DURATION * 1000)

class ScanManager {
public:
    ScanManager(DeviceManager& devices);
    
    // Scanning control
    void begin();
    void startScan();
    void stopScan();
    bool isScanning() const { return scanning; }
    bool isScanExpired() const;
    int cleanupStaleDevices();
    unsigned long getLastScanMillis() const { return lastScanCompletionTime; }
    
    // Callback handler (called from global callback)
    void handleScanResult(ble_gap_evt_adv_report_t* report);
    
private:
    DeviceManager& devices;
    bool scanning;
    unsigned long scanStartTime;
    unsigned long lastScanCompletionTime;
    
    // Helper methods
    bool parseGauge(ble_gap_evt_adv_report_t* report, char* name, uint8_t nameSize, BatteryPacket& packet);
};

#endif // SCAN_MANAGER_H
