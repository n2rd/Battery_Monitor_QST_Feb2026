#include "ScanManager.h"

// Debug level from main
extern int g_debug_level;

ScanManager::ScanManager(DeviceManager& devs) 
    : devices(devs), scanning(false), scanStartTime(0), lastScanCompletionTime(0) {
}

void ScanManager::begin() {
    // Scanner is initialized in main setup
}

void ScanManager::startScan() {
    scanning = true;
    scanStartTime = millis();
    devices.markAllStale();          // Mark all known devices stale; cleared when seen this cycle
    Bluefruit.Scanner.start(0);  // 0 = continuous
    
#if DEBUG >= 1
    Serial.println("BLE scanning started for 60 seconds");
#endif
}

void ScanManager::stopScan() {
    scanning = false;
    lastScanCompletionTime = millis();
    Bluefruit.Scanner.stop();
    
#if DEBUG >= 1
    Serial.println("BLE scanning stopped");
#endif
}

int ScanManager::cleanupStaleDevices() {
    // Remove devices that were not seen (received a packet) during this scan cycle
    int removed = devices.removeStaleDevices();
    
#if DEBUG >= 1
    if (removed > 0) {
        Serial.printf("Removed %d stale device(s) not seen in this scan cycle\n", removed);
    }
#endif
    
    return removed;
}

bool ScanManager::isScanExpired() const {
    return scanning && (millis() - scanStartTime > BLE_SCAN_DURATION);
}

// Find one field in an advertisement. Returns its length, or -1 if absent. Checks
// lengths itself because any nearby device can send malformed data.
static int findField(ble_gap_evt_adv_report_t* report, uint8_t type, const uint8_t*& value) {
    const uint8_t* data = report->data.p_data;
    int len = report->data.len;
    for (int pos = 0; pos + 1 < len && data[pos] > 0; pos += data[pos] + 1) {
        if (pos + data[pos] >= len) break;
        if (data[pos + 1] == type) {
            value = data + pos + 2;
            return data[pos] - 1;
        }
    }
    return -1;
}

// Accept only our gauges: an "FG" name plus manufacturer data with our company ID and
// exactly the packet's length. The gauge puts both in every advertisement.
bool ScanManager::parseGauge(ble_gap_evt_adv_report_t* report, char* name, uint8_t nameSize, BatteryPacket& packet) {
    const uint8_t* value;
    int len = findField(report, BLE_GAP_AD_TYPE_COMPLETE_LOCAL_NAME, value);
    if (len < 0) len = findField(report, BLE_GAP_AD_TYPE_SHORT_LOCAL_NAME, value);
    if (len < 0 || len >= nameSize) return false;
    memcpy(name, value, len);
    name[len] = 0;
    if (strncmp(name, BATTERY_NAME_PREFIX, strlen(BATTERY_NAME_PREFIX)) != 0) return false;

    len = findField(report, BLE_GAP_AD_TYPE_MANUFACTURER_SPECIFIC_DATA, value);
    if (len != (int)sizeof(BatteryPacket)) return false;
    memcpy(&packet, value, sizeof(packet));
    return packet.manufacturer == BATTERY_COMPANY_ID;
}

void ScanManager::handleScanResult(ble_gap_evt_adv_report_t* report) {
    char name[32];
    BatteryPacket packet;

    if (parseGauge(report, name, sizeof(name), packet)) {
        int index = devices.addOrUpdateDevice(report->peer_addr.addr, name, report->rssi, scanStartTime);
        devices.updateDeviceData(index, packet);
#if DEBUG >= 1
        Serial.printf("Gauge %s: %u%% SOC, %.2f Ah left, %.2f Ah used, status 0x%02X\n", name, packet.soc_percent,
                      packet.ah_hundredths / 100.0, packet.ah_used_hundredths / 100.0, packet.status);
#endif
    }
    Bluefruit.Scanner.resume();
}
