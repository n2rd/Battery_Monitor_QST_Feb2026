#include <Arduino.h>
#include <Wire.h>
#include <time.h>
#include <INA228.h>
#include <bluefruit.h>
#include <InternalFileSystem.h>

#if DEBUG > 0
  #include <Adafruit_TinyUSB.h>
#endif

#include "Configuration.h"
#include "BatteryConfig.h"
#include "BatteryPacket.h"
#include "BatteryState.h"
#include "FCCLearner.h"
#include "NVRAMStorage.h"
#include "BatteryMonitor.h"
#include "BLETerminal.h"

void applyBleName();
uint32_t currentUnixTime();

// Until this time after power-on the gauge stays awake, so it is easy to find.
static uint32_t s_startup_until_ms = 0;

// Global objects
INA228 ina(0x40);
BatteryState batteryState;
FCCLearner fccLearner;
BatteryMonitor batteryMonitor(ina, batteryState, fccLearner);
NVRAMStorage nvramStorage;
BatteryPacket bleData = {};

// Largest value the packet can carry, rather than wrapping round to a small one.
static uint16_t toU16(float v) {
    if (v <= 0.0f)     return 0;
    if (v >= 65535.0f) return 65535;
    return (uint16_t)(v + 0.5f);
}

static void fillPacket() {
    bleData.manufacturer  = BATTERY_COMPANY_ID;
    bleData.voltage_mv    = toU16(batteryMonitor.getVoltage() * 1000.0f);
    bleData.temp_tenths   = (int16_t)lroundf(batteryMonitor.getTemperature() * 10.0f);
    bleData.ah_hundredths = toU16(batteryState.mAh_available / 10.0f);
    bleData.ah_used_hundredths = toU16(batteryState.totalUsed() / 10.0f);
    bleData.soc_percent   = (uint8_t)toU16(constrain(batteryState.soc, 0.0f, 1.0f) * 100.0f);
    bleData.timestamp     = currentUnixTime();
    bleData.status        = batteryState.status;
    if (!batteryState.state_known) bleData.status |= BATTERY_SOC_ESTIMATED;
}

// ============================================================================
// SOFTWARE RTC
// ============================================================================
uint32_t rtcEpoch       = 0;
uint32_t rtcEpochMillis = 0;

uint32_t currentUnixTime() {
    return rtcEpoch + (uint32_t)((millis() - rtcEpochMillis) / 1000UL);
}

static uint32_t compileTimeEpoch() {
    const char* months = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int month = 0;
    for (int i = 0; i < 12; i++) {
        if (strncmp(__DATE__, months + i * 3, 3) == 0) { month = i + 1; break; }
    }
    if (month == 0) return 0;
    struct tm t = {};
    t.tm_year  = atoi(__DATE__ + 7) - 1900;
    t.tm_mon   = month - 1;
    t.tm_mday  = atoi(__DATE__ + 4);
    t.tm_hour  = atoi(__TIME__);
    t.tm_min   = atoi(__TIME__ + 3);
    t.tm_sec   = atoi(__TIME__ + 6);
    t.tm_isdst = -1;
    time_t ep = mktime(&t);
    return (ep == (time_t)-1) ? 0 : (uint32_t)ep;
}

// ============================================================================
// LED
// ============================================================================
#ifndef LED_PIN
  #define LED_PIN LED_BUILTIN
#endif
#ifndef LED_ACTIVE_LOW
  #define LED_ACTIVE_LOW 0
#endif

static SemaphoreHandle_t wakeupSemaphore = NULL;
static TimerHandle_t     sleepTimer      = NULL;

void sleepTimerCallback(TimerHandle_t xTimer) {
    (void)xTimer;
    BaseType_t higher = pdFALSE;
    if (wakeupSemaphore) xSemaphoreGiveFromISR(wakeupSemaphore, &higher);
    portYIELD_FROM_ISR(higher);
}

static inline void ledOn()  { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? LOW  : HIGH); }
static inline void ledOff() { digitalWrite(LED_PIN, LED_ACTIVE_LOW ? HIGH : LOW ); }

// ============================================================================

void setupBLE();
void updateAdvertising();
void enterSleep(uint32_t sleep_ms);

void setup() {
#if DEBUG > 0
    Serial.begin(115200);
    while (!Serial && millis() < 5000) delay(10);
    Serial.println("\n\n\n=== DEVICE STARTING ===");
    Serial.flush();
#endif

    // Initialize LittleFS for config storage
    InternalFS.begin();

    configBegin();

#if DEBUG >= 1
    Serial.printf("FuelGaugeBat v%d, BLE packet v%d\n", FUELGAUGEBAT_VERSION, BATTERY_PACKET_VERSION);
    Serial.printf("Battery: %s (%s), %.0f Ah\n", g_config.bat_name, g_config.description, g_config.rated_ah);
    Serial.printf("I_QUIT: %.3f A, Shunt: %.5f Ω\n", g_config.i_quit, g_config.shunt_resistance_ohms);
#endif

    // The core clears the RESETREAS register before setup() runs, but keeps a copy.
    uint32_t resetReason = readResetReason();
    bool isPowerOnReset = (resetReason == 0);
    if (isPowerOnReset) s_startup_until_ms = millis() + (uint32_t)g_config.startup_wake_seconds * 1000UL;
#if DEBUG >= 1
    Serial.printf("Reset reason: 0x%08X (%s)\n", resetReason,
                  isPowerOnReset ? "POWER-ON (BMS cut or first boot)" : "normal reset");
    Serial.flush();
#endif

    Wire.begin();

    pinMode(LED_PIN, OUTPUT);
    ledOff();
    wakeupSemaphore = xSemaphoreCreateBinary();

#if INITIALIZE_NVRAM
    nvramStorage.clear();
#endif

    uint32_t savedEpoch = 0;
    bool loaded = nvramStorage.loadAll(fccLearner, batteryState, savedEpoch);
    if (loaded) {
        rtcEpoch = savedEpoch;
    } else {
        fccLearner.reset();
        batteryState = BatteryState();
        rtcEpoch = compileTimeEpoch();
    }
    rtcEpochMillis = millis();

#if DEBUG >= 1
    Serial.printf("Software RTC epoch: %lu  (millis=%lu)\n", rtcEpoch, rtcEpochMillis);
    Serial.flush();
#endif

    // After a power cut the INA228's count is lost, along with whatever flowed meanwhile.
    if (loaded && !isPowerOnReset) batteryMonitor.resume();
    else                           batteryMonitor.restart(loaded);
    batteryMonitor.save(nvramStorage, currentUnixTime());

    setupBLE();

#if DEBUG > 1
    Serial.println("Fuel Gauge Battery Broadcaster started");
#endif
}

// Awake for the whole cycle, not just the advertising window?
static bool stayAwake() {
#if DEBUG > 1
    return true;
#else
    return Bluefruit.connected() || (int32_t)(s_startup_until_ms - millis()) > 0;
#endif
}

// One measurement cycle. Cycles keep the same length whether the gauge sleeps, is
// starting up or has a client connected, because rest is counted in cycles.
void loop() {
    uint32_t cycle_start = millis();
    uint32_t wake_ms     = (uint32_t)g_config.wake_time * 1000UL;
    uint32_t cycle_ms    = wake_ms + (uint32_t)g_config.sleep_duration * 1000UL;

    batteryMonitor.update();
    nvramStorage.saveIfNeeded(fccLearner, batteryState, currentUnixTime());
    updateAdvertising();

#if DEBUG > 1
    Serial.printf("%s %.4f A, %.3f V, %.1f C, %.2f Ah avail, %d %%, relax %d/%d\n",
                  g_config.bat_name, batteryMonitor.getCurrent(), bleData.voltage_mv / 1000.0,
                  bleData.temp_tenths / 10.0, bleData.ah_hundredths / 100.0, bleData.soc_percent,
                  batteryState.relaxed_period_count, g_config.relaxation_samples);
#endif

    bool     was_connected = Bluefruit.connected();
    uint32_t elapsed;
    while ((elapsed = millis() - cycle_start) < wake_ms || (stayAwake() && elapsed < cycle_ms)) {
        BLETerminal::poll();
        if ((bool)Bluefruit.connected() != was_connected) {
            was_connected = !was_connected;
            updateAdvertising();        // the advertising type depends on this
        }
        delay(20);
    }

    if (elapsed < cycle_ms) enterSleep(cycle_ms - elapsed);
}

void setupBLE() {
    Bluefruit.begin();

    BLETerminal::begin();  // Initialize Nordic UART Service

    applyBleName();
    Bluefruit.setTxPower(4);
    // Advertising starts with the first updateAdvertising() in loop()
}

// The advertised name is "FG" plus the first 5 characters, all the packet has room for.
void applyBleName() {
    char ble_name[8];
    snprintf(ble_name, sizeof(ble_name), BATTERY_NAME_PREFIX "%.5s", g_config.bat_name);
    Bluefruit.setName(ble_name);
#if DEBUG >= 1
    Serial.printf("BLE device name: %s\n", ble_name);
#endif
    if (Bluefruit.connected() || Bluefruit.Advertising.isRunning()) updateAdvertising();
}

void updateAdvertising() {
    Bluefruit.Advertising.stop();
    delay(200);  // let it stop cleanly

    batteryMonitor.refresh();
    fillPacket();

    // While a terminal is connected no second one can join, but monitors must still
    // hear the gauge, so carry on advertising as non-connectable.
    Bluefruit.Advertising.setType(Bluefruit.connected()
                                  ? BLE_GAP_ADV_TYPE_NONCONNECTABLE_SCANNABLE_UNDIRECTED
                                  : BLE_GAP_ADV_TYPE_CONNECTABLE_SCANNABLE_UNDIRECTED);

    Bluefruit.Advertising.clearData();
    Bluefruit.ScanResponse.clearData();
    Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
    Bluefruit.Advertising.addData(BLE_GAP_AD_TYPE_MANUFACTURER_SPECIFIC_DATA, &bleData, sizeof(bleData));
    Bluefruit.Advertising.addName();
    Bluefruit.Advertising.restartOnDisconnect(true);
    Bluefruit.Advertising.setInterval(160, 160);

    bool ok = Bluefruit.Advertising.start(0);
#if DEBUG >= 1
    Serial.printf("%s: %.4fA (shunt %.4fmV), %.3fV, %.1fC, %.2fAh left, %.2fAh used, %d%% SOC, status=0x%02X\n",
                  ok ? "Advertising" : "ERROR: advertising failed",
                  batteryMonitor.getCurrent(), batteryMonitor.getShuntMilliVolts(),
                  bleData.voltage_mv / 1000.0, bleData.temp_tenths / 10.0,
                  bleData.ah_hundredths / 100.0, bleData.ah_used_hundredths / 100.0,
                  bleData.soc_percent, bleData.status);
#endif
    (void)ok;
}

void enterSleep(uint32_t sleep_ms) {
    Bluefruit.Advertising.stop();
    delay(50);

#if DEBUG > 1
    Serial.println("BLE advertising stopped");
#endif

    Wire.end();
    pinMode(PIN_WIRE_SDA, INPUT_PULLUP);
    pinMode(PIN_WIRE_SCL, INPUT_PULLUP);

    ledOff();
#ifdef LED_BLUE
    digitalWrite(LED_BLUE, HIGH);
    pinMode(LED_BLUE, OUTPUT);
#endif

#if DEBUG > 0
    Serial.printf("Entering System ON sleep for %lu ms...\n", (unsigned long)sleep_ms);
    Serial.flush();
#endif

    if (!sleepTimer) {
        sleepTimer = xTimerCreate("sleep",
                                  pdMS_TO_TICKS(sleep_ms),
                                  pdFALSE, NULL, sleepTimerCallback);
    } else {
        xTimerChangePeriod(sleepTimer,
                           pdMS_TO_TICKS(sleep_ms),
                           0);
    }
    xTimerStart(sleepTimer, 0);
    xSemaphoreTake(wakeupSemaphore, portMAX_DELAY);
    xTimerStop(sleepTimer, 0);

    Wire.begin();

#if DEBUG > 0
    Serial.println("Awoke from sleep");
    Serial.flush();
#endif
}
