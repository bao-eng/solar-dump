# solar-dump

Solar-surplus immersion-heater controller for the **Arduino Nano ESP32**
(ESP32-S3 / u-blox NORA-W106), built with **ESP-IDF** and managed by **pixi**.

It listens to a Victron SmartSolar MPPT and SmartShunt over BLE (Instant
Readout), drives a heater MOSFET with 1 kHz PWM to dump excess PV current into a
12 V immersion element, logs everything to a microSD card, and exposes a USB
serial console plus a WiFi web dashboard.

## Features

- **Victron BLE** passive observer (NimBLE) with mbedTLS AES decrypt of MPPT +
  SmartShunt Instant Readout advertisements.
- **Heat control** (1 s loop):
  - Auto mode: thermostat (`t_on`/`t_off`) + integral surplus regulator driven
    by SmartShunt net current.
  - Forced mode: drives 100 % duty regardless of solar, gated by min battery
    voltage and a target-temperature / duration cutoff.
  - MOSFET over-temp latch: shutdown at 80 °C, recover at 60 °C (2nd DS18B20).
- **Sensors:** two DS18B20 (tank + MOSFET), SD2405 RTC (DFR0469), HLSR 50-P
  current sensor + VBAT divider on ADC1.
- **microSD logging** (power-loss-safe): monthly `YYYY-MM.csv` data log +
  `events.txt` event log, each record `fsync`'d before returning.
- **Config in NVS:** Victron MACs/keys, heat thresholds, WiFi credentials, ADC
  calibration.
- **Control surfaces:** USB-Serial-JTAG console (`esp_console`) and an
  `esp_http_server` web dashboard (live values, forced start/stop, settings,
  firmware OTA upload, log download).

## Hardware / pin map

All GPIO assignments live in [main/board.h](main/board.h) — **verify against your
wiring and the ASX00061 carrier before powering on**. Summary:

| Function | Arduino pin | GPIO |
|---|---|---|
| Heater MOSFET gate (LEDC 1 kHz) | D2 | 5 |
| Tank DS18B20 | D3 | 6 |
| MOSFET DS18B20 | D5 | 8 |
| I2C SDA/SCL (SD2405 RTC) | A4/A5 | 11/12 |
| HLSR current (ADC1) | A0 | 1 |
| VBAT divider (ADC1) | A1 | 2 |
| microSD SPI COPI/CIPO/SCK/CS | D11/D12/D13/D4 | 38/47/48/7 |

> ADC2 is unusable while WiFi is on, so both analog inputs are on ADC1.

## Build / flash (pixi)

```sh
pixi run init      # one-time: clones ESP-IDF v5.3.2 + installs esp32s3 toolchain
pixi run build     # idf.py set-target esp32s3 build
pixi run flash     # flash over USB-C (PORT=/dev/ttyACM0 by default)
pixi run monitor   # serial monitor / console
```

Override the serial port: `PORT=/dev/ttyACM1 pixi run flash`.

### Flashing: hold B1 low

The Nano ESP32's **native USB-CDC has no DTR/RTS lines**, so esptool can't
auto-reset it into download mode (otherwise you get `[Errno 71] Protocol error`).
Instead, **hold the B1 pad to GND while flashing** — that forces the chip into
ROM download mode on the USB-Serial-JTAG interface, where esptool resets it over
USB-JTAG (no DTR/RTS needed):

1. Jumper **B1 → GND** (B1 = GPIO0, the boot strapping pin).
2. `pixi run flash` — runs normally to completion.
3. Remove the B1 jumper; the board resets into the new firmware.

Leave **B0** (GPIO46) alone — grounding it can cause odd reset behavior.

## First-time setup (console)

Connect with `pixi run monitor`, then:

```
rtc set 2026-06-14 12:00:00
wifi set <ssid> <password>
victron set_mac mppt  aabbccddeeff
victron set_key mppt  0123456789abcdef0123456789abcdef
victron set_mac shunt aabbccddeeff
victron set_key shunt 0123456789abcdef0123456789abcdef
status
```

Then browse to the IP shown by `wifi status` for the web dashboard.

## Console commands

`status`, `temp`, `victron show|status|set_mac|set_key`,
`heat status|set_on <C>|set_off <C>|min_batt <mV>|log on|off`,
`force start [min] [C]|force stop`, `wifi set|connect|status`,
`rtc get|set`, `sd`.

## Status LED (onboard RGB)

| State | Pattern |
|---|---|
| Healthy | green heartbeat (two short pulses / second) |
| Heating (auto or forced) | yellow heartbeat |
| Fault — MOSFET over-temp or tank-sensor failure | fast red flashing |

## Linting & formatting

```sh
pixi run lint-setup   # one-time: pyclang + codereport + Espressif clang (esp-clang)
pixi run lint         # clang-tidy via idf.py clang-check -> warnings.txt
pixi run lint-report  # render warnings.txt as html_report/
pixi run format       # astyle, ESP-IDF style (esp-idf/tools/format.sh options)
```

`lint` follows the official ESP-IDF flow (`IDF_TOOLCHAIN=clang idf.py clang-check`)
with clang-tidy's default checks. It builds a clang-native compilation database in
a **separate `build.clang/`** dir — CMake can't switch an existing build dir's
toolchain, so this keeps the GCC `build/` (the firmware you flash) untouched.
The in-tree ESP-IDF / `managed_components` are excluded, so findings cover `main/`.

## Defaults

Tank on/off 30/60 °C · forced 30 min / 45 °C · min battery 11.5 V ·
MOSFET thermal shutdown/recovery 80/60 °C.
