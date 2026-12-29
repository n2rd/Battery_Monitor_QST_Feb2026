# Display firmware

Listens for FGqst gauges and shows them on an e-ink screen. Installing it is covered in the [main README](../README.md); this page is about the hardware and code.

## Hardware

| | Adafruit Feather nRF52840 | Seeed XIAO nRF52840 |
|---|---|---|
| PlatformIO environment | `adafruit_feather_nrf52840` | `seeed_xiao_nrf52840` |
| Display | 2.13", 250x122, GDEY0213B74 | Waveshare 1.54" v2.1, 200x200, SSD1681 |
| DC | 10 | D3 |
| CS | 9 | D1 |
| Reset | not used | D0 |
| Busy | not used | D5 |
| Display SRAM CS | 6 | none |
| Data and clock | hardware SPI | D10 (MOSI), D8 (SCK) |
| Button, to GND | 5 | D4 |

The board runs from a LiPo battery, whose level is the icon at the top right.

## Screens

- **Summary**: one line per gauge with its SOC and when it was last heard.
- **Detail**: SOC, Ah left, Ah used, voltage, temperature and status for one gauge. The time at the top comes from the gauge's clock, followed by the packet version.

The button steps through summary, gauge 1, gauge 2 and so on. With only one gauge in range, the summary is skipped.

`~52%` means the SOC is an estimate. Without the `~`, the gauge is sure of it.

## How it works

It listens for 60 seconds, updates the screen, then sleeps for 5 minutes. Pressing the button wakes it early. It only listens and never transmits. Gauges not heard during a scan are removed from the list. Nothing is stored in flash.

It accepts only broadcasts with a name starting `FG`, our company ID and the exact packet length. The packet is defined in `../shared/BatteryPacket.h`, so rebuild both gauge and display if it changes.

## Settings

Set these in `include/UserConfig.h`:

| Setting | Default | Meaning |
|---|---|---|
| `MAX_DEVICES` | 10 | Most gauges to track |
| `SCAN_DURATION` | 60 | Seconds listening; must cover one full gauge cycle |
| `SLEEP_DURATION` | 300 | Seconds asleep between scans |

For serial messages, build with `DEBUG` set to 1 or 2 in the same file. Level 2 also shortens the sleep to 30 seconds.

## Files

| File | Purpose |
|---|---|
| `src/main.cpp` | Scan, draw and sleep cycle; button |
| `ScanManager` | Receives and checks broadcasts |
| `DeviceManager` | List of gauges |
| `DisplayManager` | Draws the screens |
| `HardwareManager` | Button, battery level |
| `include/Configuration.h` | Pins and defaults |
