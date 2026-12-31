# Third-party code and sources

The firmware in this folder is new code. It contains or builds on the following.

| What | Where | Source | License |
|---|---|---|---|
| Motion block format | `console/motion.hpp`, `console/pro2_report.hpp` | [PicoSwitch2](https://github.com/notsosaelin/PicoSwitch2) by notsosaelin and contributors, changed here | Apache-2.0 ([text](licenses/Apache-2.0.txt)) |
| USB replies and descriptors, wake signal | `console/pro2_protocol.hpp`, `console/wake_signal.hpp` | [Pico-NS2-Waker](https://github.com/david419kr/Pico-NS2-Waker), by way of [DS5Dongle_switch2](https://github.com/DoorWarning/DS5Dongle_switch2) and [8bitdo-2c-switch2-wake](https://github.com/nyaadesu/8bitdo-2c-switch2-wake) | MIT, below |
| Input report layout, vibration decoding | `console/pro2_report.hpp`, `console/rumble.hpp` | [espp](https://github.com/esp-cpp/espp) `switch2_pro` | MIT, below |
| Switch Pro Controller descriptor, calibration data and exchange | `console/switch1.hpp` | [GP2040-CE](https://github.com/OpenStickCommunity/GP2040-CE), rewritten | MIT, below |
| XInput descriptors | `console/xinput.hpp` | [GP2040-CE](https://github.com/OpenStickCommunity/GP2040-CE) | MIT, below |
| PS5 report descriptor and firmware report | `console/dualsense.hpp` | [DS5Dongle](https://github.com/awalol/DS5Dongle) | MIT, below |
| Switch vibration and motion formats | `console/switch1.hpp` | [Nintendo_Switch_Reverse_Engineering](https://github.com/dekuNukem/Nintendo_Switch_Reverse_Engineering) by dekuNukem, facts only | |
| PS5 report layouts | `console/dualsense.hpp` | the Linux `hid-playstation` driver and [SDL](https://github.com/libsdl-org/SDL), no code copied | |
| Steam Controller protocol facts | `controllers/steam_controller.hpp` | [SDL](https://github.com/libsdl-org/SDL) (zlib license), no code copied | |
| Steam Controller power-off command | `controllers/steam_controller.hpp` | [SteamlessController](https://github.com/ddeverill/SteamlessController/pull/115), no code copied | |

Built with [ESP-IDF](https://github.com/espressif/esp-idf) (Apache-2.0, includes NimBLE) and
[TinyUSB](https://github.com/hathach/tinyusb) (MIT, fetched by `setup.sh`).

## MIT License

Copyright (c) 2026 david419kr (Pico-NS2-Waker)

Copyright (c) 2022 esp-cpp (espp)

Copyright (c) 2024 OpenStickCommunity (gp2040-ce.info), and (c) 2021 Jason Skuby (mytechtoybox.com) (GP2040-CE)

Copyright (c) 2026 awalol (DS5Dongle)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
