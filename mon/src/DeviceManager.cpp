#include "DeviceManager.h"

DeviceManager::DeviceManager() : deviceCount(0) {
}

int DeviceManager::findDeviceByAddress(const uint8_t* addr) {
    for (int i = 0; i < deviceCount; i++) {
        if (devices[i].matchesAddress(addr)) {
            return i;
        }
    }
    return -1;
}

int DeviceManager::findOldestDevice() {
    if (deviceCount == 0) return -1;
    
    int oldestIndex = 0;
    unsigned long oldestTime = devices[0].lastSeen;
    
    for (int i = 1; i < deviceCount; i++) {
        if (devices[i].lastSeen < oldestTime) {
            oldestTime = devices[i].lastSeen;
            oldestIndex = i;
        }
    }
    
    return oldestIndex;
}

int DeviceManager::addOrUpdateDevice(const uint8_t* addr, const char* name, int8_t rssi, unsigned long scanTime) {
    // Check if device already exists
    int deviceIndex = findDeviceByAddress(addr);
    
    // Add new device if not found
    if (deviceIndex == -1) {
        if (deviceCount < MAX_DEVICES) {
            // Add to end of list
            deviceIndex = deviceCount++;
        } else {
            // Replace oldest device (LRU)
            deviceIndex = findOldestDevice();
        }
    }
    
    // Update device info
    devices[deviceIndex].updateAddress(addr);
    if (name && strlen(name) > 0) {
        devices[deviceIndex].updateName(name);
    } else if (devices[deviceIndex].name[0] == '\0') {
        devices[deviceIndex].updateName("FG???");
    }
    
    devices[deviceIndex].rssi = rssi;
    devices[deviceIndex].stale = false;  // Seen this scan cycle
    devices[deviceIndex].lastSeen = millis();
    devices[deviceIndex].lastScanTime = scanTime;  // Update scan time when device is seen
    
    return deviceIndex;
}

void DeviceManager::updateDeviceData(int index, const BatteryPacket& packet) {
    if (index >= 0 && index < deviceCount) {
        devices[index].packet = packet;
        devices[index].hasData = true;
    }
}

void DeviceManager::updateDeviceName(int index, const char* name) {
    if (index >= 0 && index < deviceCount && name) {
        devices[index].updateName(name);
    }
}

BLEDeviceInfo* DeviceManager::getDevice(int index) {
    if (index >= 0 && index < deviceCount) {
        return &devices[index];
    }
    return nullptr;
}

void DeviceManager::updateDeviceScanTime(int index, unsigned long scanTime) {
    if (index >= 0 && index < deviceCount) {
        devices[index].lastScanTime = scanTime;
    }
}

void DeviceManager::markAllStale() {
    for (int i = 0; i < deviceCount; i++) {
        devices[i].stale = true;
    }
}

int DeviceManager::removeStaleDevices() {
    int removedCount = 0;
    
    // Remove devices that were not seen during this scan cycle
    for (int i = deviceCount - 1; i >= 0; i--) {
        if (devices[i].stale) {
            // Remove by shifting array left
            for (int j = i; j < deviceCount - 1; j++) {
                devices[j] = devices[j + 1];
            }
            deviceCount--;
            removedCount++;
        }
    }
    
    return removedCount;
}
