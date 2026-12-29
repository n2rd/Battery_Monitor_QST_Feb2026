# FGqst: Bluetooth battery fuel gauge

FGqst shows how much charge is left in a 12 V LiFePO4 battery. It has two parts:

- **Gauge**: sits on the battery, counts the charge going in and out, and broadcasts the result over Bluetooth Low Energy (BLE).
- **Display**: a battery-powered e-ink screen that shows every gauge in range. You can have several of each, and they need no pairing.

You can check and set up a gauge from a phone with any BLE UART app.

**Contents:** [Parts](#parts) · [Install](#install-the-firmware) · [First-time setup](#first-time-setup) · [Commands](#commands) · [Reading the numbers](#reading-the-numbers) · [Updating](#updating) · [Problems](#problems) · [Building it yourself](#building-it-yourself)

## Parts

| Part | Supported boards |
|---|---|
| Gauge | Adafruit ItsyBitsy nRF52840 or Seeed XIAO nRF52840, with an INA228 current sensor (I2C address 0x40) |
| Display | Adafruit Feather nRF52840 with a 2.13" e-ink display (GDEY0213B74), or Seeed XIAO nRF52840 with a Waveshare 1.54" display (SSD1681) |

Wiring diagrams and 3D-printable cases (STL) are in [`Hardware/`](Hardware):

| | Wiring diagram | Case |
|---|---|---|
| Gauge, ItsyBitsy | [PDF](Hardware/battery_gauge/wiring%20diagram%20for%20battery_gauge.pdf) | [Top and bottom](Hardware/battery_gauge/Case%20for%2010A%20internal%20shunt), for the INA228 board's own 10 A shunt |
| Display, Feather | [PDF](Hardware/display/wiring%20diagram%20for%20display.pdf) | [Top, bottom and battery strap](Hardware/display) |

The gauge runs from the battery through a 5 V buck converter. There are no diagrams for the XIAO boards; the pins for the XIAO display are in [mon/README.md](mon/README.md).

- **All current must pass through the shunt**, charging as well as discharging. Anything wired around it is not counted.
- **The sensor goes in the negative lead:** VIN- to the battery negative, VIN+ to the negative of the load and charger, and VBUS through the fuse to the battery positive. Leave the VBUS jumper on the back of the Adafruit INA228 board open, as supplied; closing it with this wiring would short the battery. Current should read positive while discharging.
- **Connect nothing else to the battery negative terminal.** The gauge's own ground is on the load side of the shunt, so a second path to the battery negative bypasses the shunt.
- **Current limit:** the Adafruit INA228 board's own 15 milliohm shunt can measure about 10 A. For more, use a larger external shunt and set `shuntohm` and `maxamp`.
- **Keep the gauge powered from the battery all the time.** It has to see all the current to keep count.
- Put a fuse close to the battery.

## Install the firmware

No software is needed, only a USB data cable.

1. Download the file for your board from the Releases page:

   | Board | Gauge | Display |
   |---|---|---|
   | ItsyBitsy nRF52840 | `gauge-itsybitsy-...uf2` | - |
   | Feather nRF52840 | - | `display-feather-...uf2` |
   | XIAO nRF52840 | `gauge-xiao-...uf2` | `display-xiao-...uf2` |

2. Connect the board by USB and **press its reset button twice quickly**. A drive appears on your computer.
3. Copy the `.uf2` file onto that drive. The board restarts by itself and the drive disappears. A warning that the drive was not ejected is normal.

If the firmware does not start, open `INFO_UF2.TXT` on that drive. The SoftDevice version should be 6.1.1 for the ItsyBitsy and Feather, and 7.3.0 for the XIAO. If it isn't, update the board's bootloader using its maker's instructions.

## First-time setup

A new gauge assumes a 20 Ah battery and the shunt on the Adafruit INA228 board. Set your own values before relying on it.

### 1. Connect

Use a BLE UART (Nordic UART) app, such as Adafruit Bluefruit Connect or Serial Bluetooth Terminal. Connect to **`FGWTST`**, the name of a new gauge, and send `help`.

The gauge stays awake for 5 minutes after power is connected. After that it wakes for about 10 seconds each minute, so it can take a minute to appear. It stays awake while you are connected.

### 2. Set up your battery

Send these one at a time, with your own values. The default PIN is `1234`.

```
auth 1234
cfg ah 100
ok
cfg name W100
ok
cfg pin 5678
ok
```

`ah` is the rated capacity. The name is broadcast as `FG` plus its first 5 characters, here `FGW100`. Changing the PIN locks the gauge again, so do it last.

### 3. Calibrate the current

Skip this if `st` already agrees with a good ammeter.

1. With **no load**, send `st` and note the `Shunt=` value.
2. Connect a **steady load** with an ammeter in series. A few amps gives a better result than a small load. Send `st` several times and average the `Shunt=` values.
3. Work out the shunt resistance:

   `ohms = (loaded mV - no-load mV) / amps / 1000`

   For example, 15.09 mV loaded, 0.00 mV with no load and 1.006 A gives 0.0150 ohms.
4. Send `auth <pin>`, then `cfg shuntohm 0.0150`, then `ok`.
5. Compare `st` with the ammeter again.

Do this before relying on the gauge, because changing the shunt value clears the charge count and capacity history.

### 4. Set the clock (optional)

`time 20261228 143000` sets it to 28 December 2026, 14:30:00. The clock is used for dates in `hist` and the time on the display.

### 5. Let it learn your battery

1. Charge fully, disconnect the charger and loads, and leave the battery to rest for a little over an hour. The gauge now knows its charge.
2. Use the battery until it is nearly empty, then rest it again for over an hour. The gauge measures the real capacity.

It also works the other way round, from empty to full. See [Reading the numbers](#reading-the-numbers).

## Commands

Anyone can read values. Changing them needs the PIN.

| Command | PIN | What it does |
|---|:---:|---|
| `help` | | List the commands |
| `st` | | Show the current status |
| `hist` | | Show the last 10 capacity measurements and charge corrections |
| `rx` | | Show how long the battery has been resting |
| `cfg` | | Show all settings |
| `cfg help` | | List the setting names |
| `cfg <key>` | | Show one setting, for example `cfg ah` |
| `cfg <key> <value>` | Yes | Change a setting, for example `cfg vhi 13.45` |
| `time` | | Show the clock |
| `time yyyymmdd hhmmss` | Yes | Set the clock |
| `reset state` | Yes | Estimate the charge again from voltage; keeps the capacity history |
| `reset hist` | Yes | Also clear the capacity history |
| `reset factory` | Yes | Also restore every setting, including the PIN and shunt value |
| `auth <pin>` | | Unlock changes |
| `lock` | | Lock again |

The gauge locks when you disconnect, and disconnects you after 10 minutes without a command. Some changes ask you to type `ok`; anything else cancels them.

### Settings

| Key | Default | Range | Meaning |
|---|---|---|---|
| `name` | `WTST` | 1-15 characters | Battery name; the first 5 are broadcast. Asks for `ok` |
| `desc` | `Test` | up to 180 characters | Your own notes |
| `pin` | `1234` | 4-6 digits | Unlocks changes. Asks for `ok` |
| `ah` | 20 | 1-9999 | Rated capacity in Ah. Asks for `ok`; **clears history** |
| `shuntohm` | 0.015 | 0.0001-0.1 | Shunt resistance in ohms. Asks for `ok`; **clears history** |
| `maxamp` | 10 | 0.1-500 | Largest current to measure, in amps. The shunt also limits it, to 0.164 / `shuntohm` |
| `iqamp` | 0.010 | 0.001-10 | Below this current, in amps, the battery counts as resting |
| `vhi` | 13.40 | 10-20 | Resting voltage at or above which the battery is known to be nearly full |
| `vlo` | 12.80 | 8-18 | Resting voltage at or below which it is known to be nearly empty |
| `rwinsec` | 3600 | 60-86400 | Rest needed before voltage is trusted, in seconds |
| `rsamp` | 60 | 2-3600 | Readings during that time; `rwinsec` / `rsamp` is the seconds between readings |
| `wakesec` | 10 | 1-3600 | Seconds awake for each reading |
| `startupwakesec` | 300 | 1-3600 | Seconds awake after power is connected |

Settings survive power loss and firmware updates. The displays listen for 60 seconds at a time, so keep the time between readings at 60 seconds or less.

The PIN prevents accidents, but it is not strong security: BLE traffic is not encrypted.

## Reading the numbers

```
Status: Discharging
V=13.12V I=1.0060A
Shunt=15.0900mV
SOC=61% Ah=12.2 KNOWN
Used=7.80 Ah
T=25.1C 14:23
SOH=not yet measured, rated 20.0 Ah
```

- **SOC** (state of charge) is the percentage left. `Ah` is the charge left.
- **`KNOWN` or `EST`**: a LiFePO4 battery's voltage hardly changes between about 20% and 80%, so voltage alone cannot tell you the charge there. SOC is an estimate (`EST`, shown as `~52%` on the display) until the battery has rested for an hour nearly full or nearly empty.
- **Used** is the charge taken out since full. It keeps counting if the battery lasts longer than expected, while SOC stays at 0%. A rest at either end recalculates it.
- **FCC** (full charge capacity) is the capacity the gauge measured between two rests, one at each end. **SOH** (state of health) compares it with the rated capacity.

If power to the gauge is lost, SOC goes back to an estimate until the next full rest. Settings and history are kept.

## Updating

Copy the new `.uf2` file on in the same way as the first time. Settings, charge and history are kept, as long as the gauge stays connected to the battery.

Check the release notes: when the broadcast format changes, gauges and displays must be updated together or the display will not show the gauge.

To start again with a clean gauge, use `reset factory`.

## Problems

| Problem | Try |
|---|---|
| Gauge not in the app | Wait a minute, or disconnect and reconnect its power to keep it awake for 5 minutes |
| `Locked. Authenticate first` | Send `auth <pin>` |
| Current reads almost zero | Check that the load current really goes through the shunt |
| Current is negative under load | Swap VIN+ and VIN- |
| SOC never becomes `KNOWN` | Use `rx` to check the battery is resting, and `st` to check the voltage has passed `vhi` or `vlo`. Small loads above `iqamp` prevent resting |
| Display shows no gauges | Move closer, wait for the next scan (every 6 minutes, or press the button), and check both have matching firmware |

## Building it yourself

You need [PlatformIO](https://platformio.org), as a VS Code extension or the `pio` command.

1. Put your own values in `bat/include/UserConfig.h`: remove the `//` from a line and change the value. This is optional, as everything except the voltage table and a few limits can also be set over BLE.
2. Connect the board by USB, then build and upload:

   ```bash
   cd bat                                        # gauge; use mon for the display
   pio run -t upload                             # ItsyBitsy gauge or Feather display
   pio run -e seeed_xiao_nrf52840_sense -t upload   # XIAO gauge
   pio run -e seeed_xiao_nrf52840 -t upload         # XIAO display
   ```

3. `pio device monitor` shows the gauge's serial messages. Set `DEBUG` to 1 in `bat/include/Configuration.h` first, as they are off by default.

**When both are used, the most recent change to a setting wins.** A setting changed over BLE survives reflashing, until you edit that same value in `UserConfig.h`. This means installing a release file over a gauge you built with your own `UserConfig.h` puts the values you had set there back to the defaults.

The gauge is set up for 12 V LiFePO4. For another type, change the voltage table, thresholds and `USER_LEARN_ON_CHARGE` in `UserConfig.h`.

`./make_release.sh` builds all four release files into `release/`, using default settings rather than your own.

| Folder | Contents |
|---|---|
| `bat/` | Gauge firmware ([details](bat/README.md)) |
| `mon/` | Display firmware ([details](mon/README.md)) |
| `shared/` | The broadcast format both use |
| `Hardware/` | Wiring diagrams and case files |

## License

MIT, see [LICENSE](LICENSE).
