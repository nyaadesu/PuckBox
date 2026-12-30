# PuckBox firmware

Plug a Seeed XIAO ESP32-S3 into the Switch 2 dock and use a Steam Controller as a Pro Controller 2.

- Buttons, sticks, motion and vibration
- Turning the controller on wakes the console
- Putting the console to sleep turns the controller off

It works on a real Switch 2. The settings page has not been tried on real hardware yet.

## Build

Needs ESP-IDF v6.1.

```sh
./setup.sh
idf.py build
idf.py -p PORT erase-flash flash
```

To flash again later, hold BOOT while plugging the board into the PC.

## Use

1. On the console, turn on **Pro Controller Wired Communication**.
2. Plug the board into the dock with the console on.
3. Put the Steam Controller in Bluetooth mode: from off, hold B + R1 + Steam.

| BOOT button | Does |
|---|---|
| 1 press | accept a new controller for two minutes |
| 3 presses | open settings |
| 5 presses | put the default settings back |
| hold 10 s | forget all controllers |

| Light | Meaning |
|---|---|
| on | a controller is connected |
| slow blinking | settings are open |
| fast blinking | waiting for a new controller |
| short blink every 2 s | looking for your controller |
| off | console asleep |

## Buttons

L4 and R4 are GL and GR. R5 is C. A finger on a trackpad moves that side's stick.

## Settings

Change the button layout, trackpads, trigger point and vibration from your phone, with PuckBox still in the dock.

1. Press BOOT three times.
2. Open the [settings page](https://nyaadesu.github.io/PuckBox/) in Chrome on Android or a computer.
3. Press **Connect** and pick PuckBox.

Changes apply right away and are kept. Settings close after two minutes with nothing connected, or after ten minutes.
iPhone browsers can't use Bluetooth.

## Layout

| Folder | Does |
|---|---|
| `controllers/` | talks to the controller. A new kind is one file and a line in `main/app_main.cpp` |
| `translate/` | turns controller input into console input |
| `console/` | the Switch 2: USB, motion, vibration, wake and sleep |
| `config/`, `web/` | the settings page and the board's side of it |

`host_tests/run.sh` tests the parts that do not need the board.

## Log

The USB port is busy, so the board keeps a short log in flash:

```sh
esptool.py read_flash 0x620000 0x10000 log.bin
```

[Credits and licenses](NOTICES.md)
