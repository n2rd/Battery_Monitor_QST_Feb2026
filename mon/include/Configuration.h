#ifndef CONFIGURATION_H
#define CONFIGURATION_H

#include "UserConfig.h"  // first, so its values win

// ============================================================================
// VERSION INFORMATION
// ============================================================================
#define FUELGAUGEMON_VERSION "2.10"

// ============================================================================
// DEBUG CONFIGURATION
// ============================================================================
// Debug level: 0=none, 1=errors only, 2=verbose
#ifndef DEBUG
#define DEBUG 0
#endif

// ============================================================================
// HARDWARE PIN CONFIGURATION (Board-Specific)
// ============================================================================
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
  // Pin definitions for Seeed XIAO nRF52840
  // Display: Waveshare 1.54" v2.1 (SSD1681, 200x200)
  // Uses hardware SPI: MOSI=D10(P1.15), SCK=D8(P1.13)
  #define BUTTON_PIN         4   // D4 / P0.04
  #define DISPLAY_POWER_PIN  2   // D2 / P0.28 — FET gate, HIGH = display on
  #define EPD_DC             3   // D3 / P0.29
  #define EPD_CS             1   // D1 / P0.03
  #define EPD_RESET          0   // D0 / P0.02
  #define EPD_BUSY           5   // D5 / P0.05
  #define SRAM_CS           -1   // No SRAM chip
  // Battery ADC: VBAT_ENABLE (P0.14) pull LOW to enable; PIN_VBAT (P0.31) = Arduino pin 32
  // Both VBAT_ENABLE and PIN_VBAT are defined in the Seeed XIAO variant.h
#else
  // Pin definitions for Feather nRF52840
  #define DISPLAY_POWER_PIN 12
  #define BUTTON_PIN         5
  #define EPD_DC            10
  #define EPD_CS             9
  #define EPD_BUSY          -1
  #define SRAM_CS            6
  #define EPD_RESET         -1
  #define BATTERY_PIN       A6
#endif

#define BUTTON_DEBOUNCE_DELAY 200  // Button debounce delay in milliseconds

// ============================================================================
// DEVICE CONFIGURATION
// ============================================================================
// Factory defaults. Override them in UserConfig.h rather than here.
#ifndef MAX_DEVICES
#define MAX_DEVICES 10
#endif
#ifndef SCAN_DURATION
#define SCAN_DURATION 60    // seconds; must cover one full gauge cycle
#endif
#ifndef SLEEP_DURATION
#define SLEEP_DURATION 300  // seconds
#endif
// Screen updates automatically after each scan completes

// ============================================================================
// TIME TRACKING (without RTC)
// ============================================================================
// Since we use millis() for timestamps, we need to track boot time
// This allows us to calculate relative timestamps ("X min ago")

#endif // CONFIGURATION_H
