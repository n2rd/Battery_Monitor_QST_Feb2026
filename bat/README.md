# FuelGaugeBat — BLE Battery Fuel Gauge

Installing and using the gauge is covered in the [main README](../README.md); this page is about the firmware.

A battery fuel gauge for nRF52840 that monitors state-of-charge (SOC), state-of-health (SOH), and broadcasts live data via BLE advertisements. Features adaptive full-charge capacity (FCC) learning, intelligent power management, and a BLE ASCII terminal for configuration and status queries.

---

## Hardware

### Supported Boards
| Board | PlatformIO env |
|-------|----------------|
| Adafruit ItsyBitsy nRF52840 | `adafruit_itsybitsy_nrf52840` |
| Seeed Studio XIAO nRF52840 | `seeed_xiao_nrf52840_sense` |

### Sensors
- **INA228** current/voltage/temperature monitor at I2C address `0x40`
  - Measures bus voltage, shunt current, and die temperature
  - Temperature source: INA228 die sensor (no external thermistor)
- Shunt resistor value is runtime-configurable (default 15 mΩ, as on the Adafruit INA228 board)

---

## Quick Start

1. Put your battery's values in `include/UserConfig.h` (see [Configuration](#configuration))
2. Flash the firmware: `pio run -t upload`
3. Follow [First-time setup](../README.md#first-time-setup) in the main README

---

## Configuration

Settings come from three layers, later ones overriding earlier ones:

1. `include/FactoryDefaults.h` - a complete set of values, not meant to be edited
2. `include/UserConfig.h` - only the values you want to change
3. Changes made over the [BLE terminal](#ble-terminal), saved in flash

**The most recent change wins, setting by setting.** A value set over BLE survives reflashing. A value you edit in `UserConfig.h` is applied the next time you flash.

`reset factory` restores `FactoryDefaults.h`, including the PIN and shunt value. `UserConfig.h` is then ignored until you edit a value in it again.

Changing the rated capacity or shunt clears SOC state and FCC history, because past counts no longer mean the same. Changing the name keeps them.

### Parameter reference

Each `USER_` name has a matching `FACTORY_` default.

| `UserConfig.h` | BLE key | Factory default | Range | Description |
|---|---|---|---|---|
| `USER_BAT_NAME` | `name` | `"WTST"` | 1-15 chars | Advertised as `FG` + first 5 characters |
| `USER_DESCRIPTION` | `desc` | `"Test"` | 0-180 chars | Free-form label |
| `USER_PIN` | `pin` | `1234` | 1000-999999 | Unlocks writes over BLE |
| `USER_RATED_AH` | `ah` | `20.0` | 1-9999 Ah | Nameplate capacity (packet shows at most 655) |
| `USER_I_QUIT_AMPS` | `iqamp` | `0.010` | 0.001-10 A | Average current below which the battery is resting |
| `USER_MAX_CURRENT_AMPS` | `maxamp` | `10.0` | 0.1-500 A | INA228 full scale |
| `USER_SHUNT_OHMS` | `shuntohm` | `0.015` | 0.0001-0.1 | Shunt resistance - **see warning below** |
| `USER_WAKE_SEC` | `wakesec` | `10` | 1-3600 s | Awake time per cycle |
| `USER_STARTUP_WAKE_SEC` | `startupwakesec` | `300` | 1-3600 s | Stay awake this long after power-on |
| `USER_RELAX_WINDOW_SEC` | `rwinsec` | `3600` | 60-86400 s | Rest needed before voltage is trusted |
| `USER_RELAX_SAMPLES` | `rsamp` | `60` | 2-3600 | Measurements per window; window / samples = cycle length |
| `USER_HIGH_VOLTAGE` | `vhi` | `13.40` | 10-20 V | High end of the SOC range; must map to 80% or more |
| `USER_LOW_VOLTAGE` | `vlo` | `12.80` | 8-18 V | Low end of the SOC range; must map to 20% or less |
| `USER_FCC_OVERSHOOT_MAX` | - | `1.3` | - | Limit on provisional FCC growth at the top |
| `USER_FCC_UNDERSHOOT_MAX` | - | `1.3` | - | Limit on provisional FCC growth at the bottom |
| `USER_LEARN_ON_CHARGE` | - | `1` | 0 or 1 | Also learn FCC while charging; use 0 for lead-acid |
| `USER_OCV_SOC_TABLE` | - | LiFePO4 12 V | up to 20 points | Resting voltage to SOC, highest first |

> **Warning — shunt resistance**: This value directly scales every current and SOC reading. Incorrect values cause silently wrong results. Change it only if you have measured your shunt, and use `cfg shuntohm` with confirmation (see BLE terminal).

### Compile-time constants

In `include/Configuration.h`:

| `Configuration.h` define | Default | Meaning |
|---------------------------|---------|---------|
| `DEBUG` | `0` | 0 = silent, 1 = key events, 2 = verbose serial |
| `INITIALIZE_NVRAM` | `0` | Set to 1 to wipe NVRAM on next boot, then set back to 0 |
| `FUELGAUGEBAT_VERSION` | `2201` | Firmware version |

---

## BLE Terminal

Commands, settings and calibration are described in the [main README](../README.md#commands).

---

## BLE Advertisement Packet

**Device name**: `FG<bat_name>` (e.g. `FGW100`)

**Type**: Connectable, scannable, undirected — display units can scan passively while a terminal app is simultaneously connected.

While a terminal is connected the gauge keeps measuring and advertising (as non-connectable), so displays still see it.

**Manufacturer specific data**: 16 bytes (packet version 3002: voltage, temperature, Ah left, Ah used, SOC, time, status), defined once in `../shared/BatteryPacket.h` for both the gauge and the displays. The top bit of the status byte is set while SOC is only an estimate, which displays show as `~52%`. Reflash both sides if the packet changes.

---

## How It Works

### Measurement cycle

Each cycle (default: 10 s active, ~50 s sleep):
1. Wake, re-validate INA228 over I2C
2. Read voltage, current, temperature
3. Update SOC via coulomb counting
4. Apply high-end or low-end SOC corrections if battery is relaxed
5. Update BLE advertisement payload
6. Save state to NVRAM
7. Sleep (System ON, RAM retained, INA228 continues accumulating charge)

### Rest detection

The battery is resting when its average current over a cycle stays below `USER_I_QUIT_AMPS`. Voltage is trusted only after `USER_RELAX_SAMPLES` resting cycles in a row.

### SOC: known or estimated

Between 20% and 80% the voltage curve is too flat to give a reliable SOC, so the gauge tracks whether SOC can be trusted (`state_known`):

- **Known** only after a full rest at or beyond either voltage threshold. SOC is corrected at that moment and counted from there.
- **Estimated** after a power loss or `reset state`, until the next such rest. After a power loss, if voltage falls in the flat region, the last saved SOC is kept as the estimate.

### Learning full charge capacity (FCC)

FCC is measured when the battery goes from one known end of the range to the other: charge counted / change in SOC. SOH is the average of the last 10 measurements / rated capacity.

Losing trust in SOC on the way discards the start point, so nothing is learned from unreliable data. If charge keeps flowing past 100% or 0% while SOC is known, working capacity grows provisionally. That never enters the measured history or SOH, and the next measurement replaces it.

### Saving to flash

Battery state goes to the 2 MB flash chip on the board; settings go to the nRF52840's internal flash. State is saved when SOC moves 1%, something important changes, or an hour passes. Saves go round 256 slots in the last 64 KB of the chip so that no part wears out, and an interrupted save leaves the previous one intact. The chip is powered down between saves. If it fails, state is saved in internal flash instead and the serial log says so.

A reset can therefore set the clock back by up to an hour; use `time` to correct it.

---

## Build Workflow

```bash
pio run -t upload
```

To change the active board, set `default_envs` in `platformio.ini`:
```ini
[platformio]
default_envs = seeed_xiao_nrf52840_sense
```

---

## File Structure

```
shared/BatteryPacket.h         # BLE packet, used by bat and mon
bat/include/
  UserConfig.h                 # your settings - the only file to edit
  FactoryDefaults.h            # factory settings
  BatteryConfig.h              # settings in use: load, save, factory reset
  Configuration.h              # debug level, firmware version
  BatteryMonitor.h             # sensor readings, SOC, rest detection
  BatteryState.h               # SOC and whether it is known
  FCCLearner.h                 # capacity measurements and SOH
  NVRAMStorage.h               # what is saved, and when
  StateLog.h                   # rotating saves on the flash chip
  ExternalFlash.h              # access to the flash chip
  BLETerminal.h                # BLE commands
bat/src/                       # matching .cpp files, plus main.cpp
```

---

## Troubleshooting

**SOC inaccurate after power cycle**
- `EST` in `st` means SOC is an estimate until the battery rests at either end
- FCC learning needs a transition from one voltage threshold to the other, with a full rest at each
- Initial estimates use rated capacity until a learning cycle completes
- High-end correction requires the battery to rest above `vhi`

**Battery never enters relaxed state**
- Lower `iqamp` if your load never fully stops; raise it if transient currents are preventing relaxation
- Check `rsamp` and `rwinsec` match your use pattern
- Use `rx` over BLE to monitor progress in real time

**Wrong current/SOC readings**
- Verify `shuntohm` exactly matches your installed shunt
- Use `cfg shuntohm` to correct it without recompiling (requires confirmation)

**BLE terminal not responding to writes**
- Authenticate first: `auth <pin>` (default PIN is `1234`)
- If session expired, re-authenticate

**Device not advertising after sleep**
- `restartOnDisconnect` is enabled — advertising resumes automatically on disconnect
- Check that `wakesec` is long enough for your scan interval
