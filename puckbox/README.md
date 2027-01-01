# PuckBox firmware

Plug a Seeed XIAO ESP32-S3 into the Switch 2 dock and use a Steam Controller as a Pro Controller 2.
On the [settings page](https://nyaadesu.github.io/PuckBox/) it can be [another controller](#controller-types) instead.

- Buttons, sticks, motion and vibration
- Turning the controller on wakes the console
- Putting the console to sleep turns the controller off

It works on a real Switch 2. Debug mode and updates have not been tried on real hardware yet.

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
| 3 presses | open settings, or close them |
| 5 presses | put the default settings back |
| hold 10 s | forget all controllers |

| Light | Meaning |
|---|---|
| on | a controller is connected |
| slow blinking | settings were just opened |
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

Each paired controller has its own settings. Pick one at the top of the page (the connected one is picked for you);
**Unpair** next to it forgets it.

Changes apply right away and are kept. Settings stay open, through restarts too, until you press BOOT three times
again, and the page reconnects by itself. Until then anyone nearby can connect. iPhone browsers can't use Bluetooth.

**Mouse test:** turns the right trackpad into a USB mouse, with the right trigger and bumper as its buttons. It belongs
to the Switch 2 type; "With controller" also works in the Switch 1 type. It is off unless you turn it on, and pressing
BOOT five times turns it off too.

## Controller types

| PuckBox acts as | For | Does | Does not |
|---|---|---|---|
| Switch 2 Pro Controller (default) | Switch 2 | everything | work on a Switch 1 |
| Switch Pro Controller | Switch 1, also Switch 2 | buttons, sticks, motion, vibration | C, GL, GR, wake the console |
| XInput (Xbox 360) | Windows, Linux, Steam Deck | buttons, sticks, analog triggers, vibration | motion; work on any console |
| PS5 controller | PC and others that take a wired one | buttons, sticks, analog triggers, motion, vibration, touchpad | adaptive triggers, audio; work on a PS5 |

Pressing BOOT five times goes back to Switch 2.

## Debug mode

Switch on **Debug mode** on the settings page to see live numbers, the last crash and the log, and to save them to a
file. The log includes the names of Bluetooth devices nearby.

## Updates

Updates can be installed from the settings page. Only files signed with your key are accepted.

To set up, once:

1. Make a key: `openssl ecparam -name prime256v1 -genkey -noout -out update_key.pem`
2. In the repository settings, make an environment called `release`, limited to `main`, and put the key file's text
   in its secret `UPDATE_KEY`.
3. Put the public half in the firmware with `tools/make_key.sh update_key.pem`, commit it, and flash once over the
   cable. Then delete the key file.

There are two channels: **stable** is built from `main`, **beta** from the `beta` branch. For each update, run
**Firmware** under the repository's Actions tab from `main` and pick the channel. Choose on the settings page which one
to follow. Then connect from the settings page and press
**Update to ...**, or choose a release's `puckbox.update` under **Install from a file**. It takes a minute or two. If
it is interrupted, or the new firmware does not start, the old one stays.

## Layout

| Folder | Does |
|---|---|
| `controllers/` | talks to the controller. A new kind is one file and a line in `main/app_main.cpp` |
| `translate/` | turns controller input into console input |
| `console/` | the Switch 2: USB, motion, vibration, wake and sleep |
| `config/`, `web/` | the settings page and the board's side of it |

`host_tests/run.sh` tests the parts that do not need the board.

## Log

The USB port is busy, so the board keeps a short log in flash. Debug mode shows it, or read it over the cable:

```sh
esptool.py read_flash 0x620000 0x10000 log.bin
```

[Credits and licenses](NOTICES.md)
