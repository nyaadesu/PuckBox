# PuckBox

A Steam Controller 2 **or an Xbox Wireless Controller** that behaves as a Switch 2 Pro Controller.

Fork of [StonedModder/Puck2Switch2](https://github.com/StonedModder/Puck2Switch2) adding Xbox Wireless Controller (BLE HID, models 1708/1914) as an alternative input: whichever pad connects first is used. See the PuckBox README in the delivery folder / release notes for Xbox pairing, mapping and limitations.

Plug in an ESP32-S3, pair your Steam Controller 2 over Bluetooth, and the Switch 2
sees a normal Pro Controller.

[![Puck2Switch2 streaming gyro to a Switch 2](docs/demo.webp)](docs/demo.mp4)

## Features

- **1:1 mimic of a Switch 2 Pro Controller** — the console believes it is one
- Native pairing with the Switch 2, no console modification
- Wakes the console from sleep
- Full motion controls (gyro + accelerometer)
- All buttons, both sticks, and analog triggers, and paddles
- Battery level reported to the console
- Bluetooth only — no dongle, no receiver, no cables to the console
- Xbox Wireless Controller (BLE) also supported as input (no gyro/paddles on Xbox)

## Requirements

- ESP32-S3 board
- Steam Controller 2 in Bluetooth mode
- A Nintendo Switch 2

## Build

Requires [ESP-IDF v6.1](https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/get-started/).

```sh
git clone https://github.com/StonedModder/Puck2Switch2.git
cd Puck2Switch2
./tools/setup.sh                      # espp submodule + nested deps + local patches
idf.py -C firmware/esp32s3 build
idf.py -C firmware/esp32s3 -p /dev/ttyACM0 flash
```

`tools/setup.sh` is idempotent and must run once before the first build: the
firmware resolves espp straight off disk (`IDF_COMPONENT_MANAGER=0`), so an
uninitialised submodule fails the build. It also applies the local
`switch2_pro` patches from `tools/patches/`.

## Pairing

1. Put the Steam Controller 2 in Bluetooth mode: from powered off, hold
   **B + R1 + Steam** until the light double-pulses.
2. On the Switch 2, pair the adapter the same way you pair a Pro Controller.
3. Press any button on the Steam Controller to wake the console.

After the first pairing, both devices reconnect automatically.

## Credits

Motion encoding is derived from [notsosaelin/PicoSwitch2](https://github.com/notsosaelin/PicoSwitch2)
(Apache-2.0). Switch 2 emulation is built on [esp-cpp/espp](https://github.com/esp-cpp/espp) (MIT).
