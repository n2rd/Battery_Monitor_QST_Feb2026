/****************************
FuelGaugeMon - Refactored (No RTC/FRAM version)
***************************/
#include <Arduino.h>
#include <bluefruit.h>
#include "Adafruit_ThinkInk.h"

// Application modules
#include "Configuration.h"      // Must be first to get pin definitions
#include "BatteryData.h"
#include "DeviceManager.h"
#include "DisplayManager.h"
#include "ScanManager.h"
#include "HardwareManager.h"

// Initialize display with board-specific driver
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
ThinkInk_154_Mono_D67 display(EPD_DC, EPD_RESET, EPD_CS, SRAM_CS, EPD_BUSY);
#else
ThinkInk_213_Mono_GDEY0213B74 display(EPD_DC, EPD_RESET, EPD_CS, SRAM_CS, EPD_BUSY);
#endif

// Initialize managers
DeviceManager deviceManager;
DisplayManager displayManager(display);
ScanManager scanManager(deviceManager);
HardwareManager hardwareManager;

// State management
int currentScreen = 0;  // 0 = summary, 1+ = detail screens
unsigned long lastScreenUpdate = 0;
volatile bool newDeviceFound = false;    // Set by scan callback; loop() does the drawing
volatile bool sleepInterrupted = false;  // Set by button ISR to break sleep early

// ISR: fires when button is pressed during sleep
void buttonISR() { sleepInterrupted = true; }

// Forward declarations
void scan_callback(ble_gap_evt_adv_report_t* report);
void handleButton();
void updateDisplay();
void enterSleep();

void setup() {
    // Detect wakeup source IMMEDIATELY before any other initialization
    pinMode(BUTTON_PIN, INPUT_PULLUP);
    delay(10);  // Allow pins to settle
    
#if DEBUG > 0
    Serial.begin(115200);
    while (!Serial && millis() < 3000) delay(10);
    Serial.println("*** SERIAL STARTED ***");
    Serial.println("*** BOOT / POWER ON ***");
    Serial.flush();
#endif
    
#if DEBUG == 2
    Serial.println("==============================");
    Serial.printf("FuelGaugeMon v%s\n", FUELGAUGEMON_VERSION);
    Serial.printf("BLE Packet v%d\n", BATTERY_PACKET_VERSION);
    Serial.println("==============================\n");
    Serial.flush();
#endif
    
#if DEBUG == 2
    Serial.println("Initializing hardware...");
    Serial.flush();
#endif
    // Initialize hardware
    hardwareManager.setupButton();
    hardwareManager.setupBatteryADC();
    
#if DEBUG == 2
    Serial.println("Enabling display power...");
    Serial.flush();
#endif
    // Enable display power
    hardwareManager.enableDisplayPower();
    
    // Add delay for hardware stabilization
    delay(200);  // For display power-up
    
#if DEBUG == 2
    Serial.println("Initializing display...");
    Serial.flush();
#endif
    // Initialize display
    displayManager.begin();
    delay(200);  // Give display time to initialize
    
#if DEBUG == 2
    Serial.println("Showing init message...");
    Serial.flush();
#endif
    displayManager.showInitMessage("Initializing...");
    delay(2000);  // Show init message
    
    // Initialize BLE for passive scanning only
    // Use 1 central role to enable scanning, but no peripheral role
    Bluefruit.begin(0, 1);  // 0 peripheral, 1 central for scanning capability
    Bluefruit.setTxPower(-40);  // Minimum TX power (-40 dBm) for safety
    
    // Disable advertising completely to prevent any transmission
    Bluefruit.Advertising.stop();
    
    // Configure passive scanning (observer mode - no scan requests)
    Bluefruit.Scanner.setRxCallback(scan_callback);
    Bluefruit.Scanner.restartOnDisconnect(false);  // Connectionless
    Bluefruit.Scanner.setInterval(160, 80);  // in units of 0.625 ms (100ms, 50ms)
    Bluefruit.Scanner.useActiveScan(false);  // CRITICAL: Passive scan only (no TX)
    
    // Start scanning
#if DEBUG == 2
    Serial.println("Starting initial BLE scan...");
#endif
    scanManager.startScan();
    
    delay(2000);
    
    // Show initial display
    updateDisplay();
    lastScreenUpdate = millis();
}

void loop() {
    // Handle button press
    handleButton();
    
    // Show newly found devices. The gap lets the e-ink panel finish its last refresh
    // and gathers several discoveries into one redraw.
    if (newDeviceFound && millis() - lastScreenUpdate > 3000) {
        newDeviceFound = false;
        if (currentScreen == 0) {
            updateDisplay();
            lastScreenUpdate = millis();
        }
    }

    // Check if BLE scan duration has expired
    if (scanManager.isScanExpired()) {
#if DEBUG >= 1
        Serial.println("*** Scan expired! Stopping scan ***");
#endif
        int oldDeviceCount = deviceManager.getDeviceCount();
        scanManager.stopScan();
        
        // Remove devices not seen in this scan
        int removedCount = scanManager.cleanupStaleDevices();
        int newDeviceCount = deviceManager.getDeviceCount();
        
        // If devices were removed and we're viewing a detail screen, adjust currentScreen
        if (removedCount > 0) {
            if (currentScreen > newDeviceCount) {
                currentScreen = 0;  // Return to summary if current device was removed
            }
            // Update display if on summary or if device count changed
            if (currentScreen == 0 || oldDeviceCount != newDeviceCount) {
                updateDisplay();
            }
        }
        
#if DEBUG >= 1
        Serial.println("BLE scan duration expired, entering sleep");
#endif
        
        // Enter sleep mode
        enterSleep();
        
        // NOTE: After sd_power_system_off(), execution NEVER reaches here
        // Device performs full reset and restarts from setup()
    }
    
    delay(100);
}

// Runs in the BLE callback task, so it must not touch the display.
void scan_callback(ble_gap_evt_adv_report_t* report) {
    int oldDeviceCount = deviceManager.getDeviceCount();
    scanManager.handleScanResult(report);
    if (deviceManager.getDeviceCount() > oldDeviceCount) newDeviceFound = true;
}

void handleButton() {
    if (hardwareManager.isButtonPressed()) {
        // Cycle to next screen
        currentScreen++;
        if (currentScreen > deviceManager.getDeviceCount()) {
            currentScreen = 0;
        }
        
#if DEBUG >= 1
        Serial.printf("Button pressed! Switched to screen %d\\n", currentScreen);
#endif
        
        updateDisplay();
        lastScreenUpdate = millis();
    }
}

void updateDisplay() {
#if DEBUG >= 1
    Serial.printf("updateDisplay() called for screen %d\n", currentScreen);
#endif

    // With a single device, skip summary and go straight to its detail screen
    if (currentScreen == 0 && deviceManager.getDeviceCount() == 1) {
        currentScreen = 1;
    }

    int batterySOC = hardwareManager.getBatterySOC();
    unsigned long currentMillis = millis();
    
    if (currentScreen == 0) {
        // Summary screen - show last scan completion time
        unsigned long lastScanMillis = scanManager.getLastScanMillis();
        displayManager.drawSummaryScreen(deviceManager, batterySOC, currentMillis, lastScanMillis);
    } else {
        // Detail screen
#if DEBUG >= 1
        Serial.printf("Getting device %d\n", currentScreen - 1);
#endif
        BLEDeviceInfo* device = deviceManager.getDevice(currentScreen - 1);
#if DEBUG >= 1
        Serial.printf("Device pointer: %p\n", device);
#endif
        if (device) {
#if DEBUG >= 1
            Serial.println("Calling drawDetailScreen...");
            Serial.flush();
#endif
            displayManager.drawDetailScreen(device, batterySOC, currentMillis);
#if DEBUG >= 1
            Serial.println("drawDetailScreen completed");
#endif
        } else {
#if DEBUG >= 1
            Serial.println("Invalid device, returning to summary");
#endif
            // Invalid device, show summary
            currentScreen = 0;
            unsigned long lastScanMillis = scanManager.getLastScanMillis();
            displayManager.drawSummaryScreen(deviceManager, batterySOC, currentMillis, lastScanMillis);
        }
    }
    
#if DEBUG == 2
    Serial.println("Display updated!");
#endif
}

void enterSleep() {
#if DEBUG >= 1
    Serial.println("Entering sleep mode (RAM retained)...");
    Serial.flush();
#endif
    
    // Calculate sleep parameters
#if DEBUG == 2
    uint32_t sleepSeconds = 30;  // 30 seconds for debug
#else
    uint32_t sleepSeconds = SLEEP_DURATION;  // 5 minutes
#endif
    
    // Wait for any in-progress EPD refresh from scan_callback to complete before redrawing.
    // On Feather (EPD_BUSY=-1) display.display() returns immediately; the panel takes ~2s.
    // Without this wait the two back-to-back display() calls collide and the panel shows blank.
    displayManager.waitForRefresh();

    // Update display with sleep info BEFORE entering sleep
    // Respect single-device redirect: show detail screen, not summary, when only one device
    int batterySOC = hardwareManager.getBatterySOC();
    unsigned long currentMillis = millis();
    unsigned long lastScanMillis = scanManager.getLastScanMillis();
    if (deviceManager.getDeviceCount() == 1) {
        BLEDeviceInfo* dev = deviceManager.getDevice(0);
        if (dev) {
            currentScreen = 1;
            displayManager.drawDetailScreen(dev, batterySOC, currentMillis);
        } else {
            displayManager.drawSummaryScreen(deviceManager, batterySOC, currentMillis, lastScanMillis, sleepSeconds);
        }
    } else {
        displayManager.drawSummaryScreen(deviceManager, batterySOC, currentMillis, lastScanMillis, sleepSeconds);
    }
    displayManager.waitForRefresh();  // Ensure e-ink refresh completes before power is cut
    
    // Stop BLE
    Bluefruit.Advertising.stop();
    delay(50);
    
    // Power down display
    displayManager.powerDown();
    delay(50);
    
    // Cut power to display and SRAM (saves significant current)
    hardwareManager.disableDisplayPower();
    
#if DEBUG >= 1
    Serial.printf("Sleeping for %lu seconds...\n", sleepSeconds);
    Serial.flush();
#endif
    
    // Turn off LEDs during sleep
    // All LEDs on XIAO nRF52840 are active-low: drive HIGH to turn off
    digitalWrite(LED_BUILTIN, HIGH);
    pinMode(LED_BUILTIN, OUTPUT);
    digitalWrite(LED_BLUE, HIGH);   // P0.06 / Arduino 11: HIGH = off
    pinMode(LED_BLUE, OUTPUT);

    // Sleep with button interrupt support for early wakeup
    sleepInterrupted = false;
    attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), buttonISR, FALLING);
    unsigned long sleepMs = (unsigned long)sleepSeconds * 1000UL;
    unsigned long sleepStart = millis();
    while (!sleepInterrupted && (millis() - sleepStart) < sleepMs) {
        delay(100);
    }
    detachInterrupt(digitalPinToInterrupt(BUTTON_PIN));
    bool wokenByButton = sleepInterrupted;
    sleepInterrupted = false;

#if DEBUG >= 1
    if (wokenByButton) {
        Serial.println("Early wakeup -- button pressed");
    } else {
        Serial.println("Waking up from sleep...");
    }
    Serial.flush();
#endif

    // Re-enable display power
    hardwareManager.enableDisplayPower();
    delay(200);

    // Reinitialize display
    displayManager.begin();
    delay(200);

    // If woken by button, advance to next screen before starting the scan
    if (wokenByButton) {
        hardwareManager.resetButtonState();
        currentScreen++;
        if (currentScreen > deviceManager.getDeviceCount()) {
            currentScreen = 0;
        }
#if DEBUG >= 1
        Serial.printf("Button wake: screen -> %d\n", currentScreen);
#endif
    }

    // Start a new scan
    scanManager.startScan();

    // Update display immediately after waking
    updateDisplay();
}
