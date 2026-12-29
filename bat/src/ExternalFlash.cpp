#include "ExternalFlash.h"
#include <Arduino.h>
#include <Adafruit_SPIFlashBase.h>   // not Adafruit_SPIFlash.h, which brings in SdFat

static const uint8_t CMD_POWER_DOWN = 0xB9;
static const uint8_t CMD_WAKE       = 0xAB;

static Adafruit_FlashTransport_QSPI s_transport;
static Adafruit_SPIFlashBase        s_flash(&s_transport);
static const SPIFlash_Device_t      s_devices[] = { GD25Q16C, P25Q16H };   // ItsyBitsy, XIAO

// Send one command byte by toggling the pins. A powered-down chip ignores the status
// requests the QSPI peripheral makes as it starts, so it has to be woken without it.
// Also leaves the pins at levels that keep the chip deselected.
static void sendCommand(uint8_t command) {
    digitalWrite(PIN_QSPI_CS, HIGH);
    pinMode(PIN_QSPI_CS, OUTPUT);
    digitalWrite(PIN_QSPI_SCK, LOW);
    pinMode(PIN_QSPI_SCK, OUTPUT);
    pinMode(PIN_QSPI_IO0, OUTPUT);
    digitalWrite(PIN_QSPI_IO2, HIGH);    // write protect and hold, both active low
    pinMode(PIN_QSPI_IO2, OUTPUT);
    digitalWrite(PIN_QSPI_IO3, HIGH);
    pinMode(PIN_QSPI_IO3, OUTPUT);

    digitalWrite(PIN_QSPI_CS, LOW);
    delayMicroseconds(1);
    for (uint8_t bit = 0x80; bit; bit >>= 1) {
        digitalWrite(PIN_QSPI_IO0, (command & bit) ? HIGH : LOW);
        delayMicroseconds(1);
        digitalWrite(PIN_QSPI_SCK, HIGH);
        delayMicroseconds(1);
        digitalWrite(PIN_QSPI_SCK, LOW);
    }
    digitalWrite(PIN_QSPI_IO0, LOW);
    delayMicroseconds(1);
    digitalWrite(PIN_QSPI_CS, HIGH);
    delayMicroseconds(100);              // time to wake up or power down
}

bool ExternalFlash::begin() {
    sendCommand(CMD_WAKE);
    return s_flash.begin(s_devices, sizeof(s_devices) / sizeof(s_devices[0]));
}

void ExternalFlash::end() {
    // nRF52840 anomaly 122: without this the QSPI peripheral keeps drawing current.
    NRF_QSPI->TASKS_DEACTIVATE = 1;
    *(volatile uint32_t*)0x40029054UL = 1;
    s_flash.end();
    sendCommand(CMD_POWER_DOWN);
}

uint32_t ExternalFlash::size() {
    return s_flash.size();
}

bool ExternalFlash::read(uint32_t address, void* data, size_t len) {
    return s_flash.readBuffer(address, (uint8_t*)data, len) == len;
}

bool ExternalFlash::write(uint32_t address, const void* data, size_t len) {
    bool ok = s_flash.writeBuffer(address, (const uint8_t*)data, len) == len;
    s_flash.waitUntilReady();
    return ok;
}

bool ExternalFlash::eraseSector(uint32_t address) {
    bool ok = s_flash.eraseSector(address / SECTOR_SIZE);
    s_flash.waitUntilReady();
    return ok;
}
