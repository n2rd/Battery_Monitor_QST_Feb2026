#ifndef DEVICE_MANAGER_H
#define DEVICE_MANAGER_H

#include <Arduino.h>
#include "BatteryData.h"
#include "Configuration.h"

class DeviceManager {
public:
    DeviceManager();
    
    // Device management
    int findDeviceByAddress(const uint8_t* addr);
    int addOrUpdateDevice(const uint8_t* addr, const char* name, int8_t rssi, unsigned long scanTime);
    BLEDeviceInfo* getDevice(int index);
    int getDeviceCount() const { return deviceCount; }
    
    // Data updates
    void updateDeviceData(int index, const BatteryPacket& packet);
    void updateDeviceName(int index, const char* name);
    void updateDeviceScanTime(int index, unsigned long scanTime);
    
    // Device cleanup — flag-based: markAllStale() at scan start, removeStaleDevices() at scan end
    void markAllStale();
    int removeStaleDevices();
    
private:
    BLEDeviceInfo devices[MAX_DEVICES];
    int deviceCount;
    
    int findOldestDevice();
};

#endif // DEVICE_MANAGER_H
