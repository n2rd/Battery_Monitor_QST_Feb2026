#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H

#include <Arduino.h>
#include "Adafruit_ThinkInk.h"
#include "BatteryData.h"
#include "DeviceManager.h"
#include <Fonts/FreeSans24pt7b.h>
#include <Fonts/FreeSans18pt7b.h>
#include <Fonts/FreeSans12pt7b.h>
#include <Fonts/FreeSans9pt7b.h>

// Select concrete display driver per board.
// Must match the instantiation in main.cpp.
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
  typedef ThinkInk_154_Mono_D67 DisplayType;
#else
  typedef ThinkInk_213_Mono_GDEY0213B74 DisplayType;
#endif

class DisplayManager {
public:
    DisplayManager(DisplayType& display);
    
    // Display control
    void begin();
    void powerDown();
    void waitForRefresh(uint32_t maxWaitMs = 3000);  // Wait for e-ink refresh to complete before cutting power
    void showInitMessage(const char* message);
    
    // Screen rendering (with relative timestamps)
    void drawSummaryScreen(DeviceManager& devices, int batterySOC, unsigned long currentMillis, unsigned long lastScanMillis, 
                          uint32_t sleepDuration = 0);
    void drawDetailScreen(BLEDeviceInfo* device, int batterySOC, unsigned long currentMillis);
    
private:
    DisplayType& display;
    int lastScreenType;  // 0=unknown, 1=summary, 2=detail — used to detect type changes needing a full clear
    
    void preDrawClear();  // White-flash pre-clear for XIAO on screen-type transitions
    // Helper methods
    void drawTopBar(int batterySOC);
    void drawBattery(int x, int y, int soc);
    void drawAh(uint16_t hundredths, const char* label, int x, int baseline, bool rightAlign);
    void formatRelativeTime(char* buffer, size_t bufferSize, unsigned long currentMillis, unsigned long eventMillis);
};

#endif // DISPLAY_MANAGER_H
