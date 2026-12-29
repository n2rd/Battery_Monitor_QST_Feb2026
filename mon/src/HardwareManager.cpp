#include "HardwareManager.h"
#include <SPI.h>

#define BUTTON_DEBOUNCE_DELAY 200

HardwareManager::HardwareManager()
    : lastButtonState(HIGH), lastButtonPress(0) {
}

void HardwareManager::setupBatteryADC() {
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    // XIAO nRF52840: dedicated battery ADC path
    // VBAT_ENABLE (P0.14) must be driven LOW to enable the 1M/510K divider to PIN_VBAT (P0.31)
    pinMode(VBAT_ENABLE, OUTPUT);
    digitalWrite(VBAT_ENABLE, LOW);
    // 12-bit ADC, 3.6V internal reference (AR_INTERNAL = 0.6V * 6)
    analogReference(AR_INTERNAL);
    analogReadResolution(12);
    pinMode(PIN_VBAT, INPUT);
#else
    // Set ADC reference to 3.6V internal reference
    analogReference(AR_INTERNAL_3_0);  // nRF52 uses 3.0V or 3.3V reference
    analogReadResolution(10);  // 10-bit ADC (0-1023)
#ifdef BATTERY_PIN
    pinMode(BATTERY_PIN, INPUT);
#endif
#endif
}

float HardwareManager::getBatteryVoltage() {
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    // XIAO: 12-bit ADC, 3.6V ref, 1M + 510K voltage divider
    // V_bat = (adcValue / 4096) * 3.6 * (1510 / 510)
    int adcValue = analogRead(PIN_VBAT);
    float voltage = ((float)adcValue / 4096.0f) * 3.6f * (1510.0f / 510.0f);
    return voltage;
#else
#ifdef BATTERY_PIN
    // Read ADC value
    int adcValue = analogRead(BATTERY_PIN);
    
    // Convert to voltage:
    // - Multiply by 2 for voltage divider
    // - Reference is 3.0V (AR_INTERNAL_3_0)
    // - 10-bit ADC has 1024 steps
    float voltage = (adcValue * 2.0 * 3.0) / 1024.0;
    
    return voltage;
#else
    return 0.0f;  // No battery ADC on this board
#endif
#endif
}

int HardwareManager::getBatterySOC() {
    float voltage = getBatteryVoltage();
    
    // Voltage to SOC lookup table
    if (voltage >= 4.1) {
        return 100;
    } else if (voltage >= 3.95) {
        return 75;
    } else if (voltage >= 3.8) {
        return 50;
    } else if (voltage >= 3.71) {
        return 25;
    } else {
        return 0;
    }
}

void HardwareManager::setupButton() {
    pinMode(BUTTON_PIN, INPUT_PULLUP);  // Back to INPUT_PULLUP
    delay(10);  // Let pin settle
    lastButtonState = digitalRead(BUTTON_PIN);  // Initialize lastButtonState after pinMode
#if DEBUG >= 2
    Serial.printf("Button pin %d configured as INPUT_PULLUP\n", BUTTON_PIN);
    Serial.printf("Initial button state: %d\n", lastButtonState);
#endif
}

void HardwareManager::enableDisplayPower() {
    // Restore SPI bus pins before turning on the FET, so the MCU is
    // driving the lines cleanly when the display GND connects.
    SPI.begin();
    pinMode(DISPLAY_POWER_PIN, OUTPUT);
    digitalWrite(DISPLAY_POWER_PIN, HIGH);  // HIGH = N-ch FET on = display GND connected
    delay(50);  // Give display power time to stabilize
}

void HardwareManager::disableDisplayPower() {
    // With an N-channel FET in the GND line, VCC is always live on the display.
    // If signal pins remain driven, back-current flows: MCU pin -> display ESD
    // diode -> VCC rail, keeping the display powered despite the FET being off.
    // Fix: tristate all signal lines FIRST, then cut the FET gate.
    SPI.end();                   // releases MOSI and SCK to INPUT (high-Z)
    pinMode(EPD_DC, INPUT);
    pinMode(EPD_CS, INPUT);
#if EPD_RESET >= 0
    pinMode(EPD_RESET, INPUT);
#endif
    // Now it is safe to cut the FET — no return path for back-current.
    digitalWrite(DISPLAY_POWER_PIN, LOW);  // N-ch FET off = display GND disconnected
}

bool HardwareManager::isButtonPressed() {
    bool buttonState = digitalRead(BUTTON_PIN);
    
#if DEBUG == 2
    static unsigned long lastPrint = 0;
    static int lastReported = -1;
    if (millis() - lastPrint > 500 || buttonState != lastReported) {
        Serial.printf("Button pin %d state: %d (last state: %d)\n", BUTTON_PIN, buttonState, lastButtonState);
        lastPrint = millis();
        lastReported = buttonState;
    }
#endif
    
    if (buttonState == LOW && lastButtonState == HIGH && 
        (millis() - lastButtonPress > BUTTON_DEBOUNCE_DELAY)) {
#if DEBUG >= 1
        Serial.println("*** Button press detected! ***");
#endif
        lastButtonPress = millis();
        lastButtonState = buttonState;
        return true;
    }
    
    lastButtonState = buttonState;
    return false;
}void HardwareManager::resetButtonState() {
    lastButtonState = digitalRead(BUTTON_PIN);
    lastButtonPress = millis();
}
