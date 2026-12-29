#ifndef HARDWARE_MANAGER_H
#define HARDWARE_MANAGER_H

#include <Arduino.h>
#include "Configuration.h"

//#define BATTERY_PIN A6

class HardwareManager {
public:
    HardwareManager();
    
    // Initialization
    void setupButton();
    void setupBatteryADC();
    
    // Battery monitoring
    float getBatteryVoltage();
    int getBatterySOC();  // Returns 0, 25, 50, 75, or 100
    
    // Button handling
    bool isButtonPressed();
    void resetButtonState();
    
    // Display power control
    void enableDisplayPower();
    void disableDisplayPower();
    
private:
    // Button state
    bool lastButtonState;
    unsigned long lastButtonPress;
};

#endif // HARDWARE_MANAGER_H
