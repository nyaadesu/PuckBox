// xbox_core.h — Xbox Wireless Controller (BLE HID, models 1708/1914, firmware
// v5.x) input-report parsing into the normalized Sc2Input state, so the rest
// of the adapter (Switch 2 mapping, macros, wake logic) works unchanged.
//
// Report layout (HID report id 1, 16-byte body; over BLE HID the report-id
// byte is NOT present in the notification, the characteristic's Report
// Reference descriptor carries it):
//   [0..1]   LX u16 LE 0..65535      [8..9]   LT 10-bit LE 0..1023 (+6 pad)
//   [2..3]   LY u16 LE (down = +)    [10..11] RT 10-bit LE 0..1023 (+6 pad)
//   [4..5]   RX u16 LE               [12]     hat 1..8 (1=N, clockwise), 0=none
//   [6..7]   RY u16 LE (down = +)    [13..14] buttons u16 LE (15 bits + pad)
//                                    [15]     bit0 = Share (1914; 1708 = 0)
// Button bits: 0=A 1=B 3=X 4=Y 6=LB 7=RB 10=View 11=Menu 12=Xbox 13=L3 14=R3
// (bits 2,5,8,9 unused). Verified against the HID report descriptor and
// usage mapping in Bluepad32 (Apache-2.0)
// src/components/bluepad32/parser/uni_hid_parser_xboxone.c
// (xbox_hid_descriptor_4_8_fw + parse_usage_firmware_v4_v5), which matches
// the v5.x BLE descriptor for report 1.
#pragma once

#include <cstddef>
#include <cstdint>

#include "sc2_core.h"

namespace s2s {

// Analog trigger travel (0..1023) at/above which ZL/ZR counts as pressed.
// The Switch side is digital; ~25% travel feels like a deliberate pull
// without requiring a full squeeze. Bluepad32 uses 32/1023 for its
// trigger-button synthesis, which is far too twitchy for ZL/ZR here.
static constexpr uint16_t XBOX_TRIGGER_CLICK = 256;

inline int16_t xbox_axis(uint16_t v) {
  // 0..65535 -> -32768..32767
  return static_cast<int16_t>(static_cast<int32_t>(v) - 32768);
}

// Parse a 16-byte Xbox BLE HID report-1 body into normalized state.
// Returns false if the buffer is too short to be that report.
inline bool parse_xbox(const uint8_t *r, size_t len, Sc2Input &out) {
  out = Sc2Input{};
  if (len < 16) return false;

  const auto axis_up = [](uint16_t v) {
    int32_t a = -static_cast<int32_t>(xbox_axis(v)); // Xbox Y is +down, we want +up
    if (a > 32767) a = 32767;
    return static_cast<int16_t>(a);
  };
  out.lx = xbox_axis(rd_u16(r, 0));
  out.ly = axis_up(rd_u16(r, 2));
  out.rx = xbox_axis(rd_u16(r, 4));
  out.ry = axis_up(rd_u16(r, 6));

  const uint16_t lt = rd_u16(r, 8) & 0x03FF;
  const uint16_t rt = rd_u16(r, 10) & 0x03FF;
  out.lt = static_cast<uint16_t>(lt * 32767u / 1023u);
  out.rt = static_cast<uint16_t>(rt * 32767u / 1023u);

  const uint16_t btn = rd_u16(r, 13);
  const auto bit = [btn](int b) { return (btn >> b) & 1u; };
  const auto set = [&out](Sc2Button b, bool v) {
    if (v) out.buttons |= (1u << b);
  };

  // Face buttons by label (Xbox A -> SC2_A -> Switch A), matching the
  // adapter's existing label-based face mapping for the Steam Controller.
  set(SC2_A, bit(0));
  set(SC2_B, bit(1));
  set(SC2_X, bit(3));
  set(SC2_Y, bit(4));
  set(SC2_LB, bit(6));
  set(SC2_RB, bit(7));
  set(SC2_VIEW, bit(10));  // View  -> Plus (same slot as SC2 View)
  set(SC2_MENU, bit(11));  // Menu  -> Minus (same slot as SC2 Menu)
  set(SC2_STEAM, bit(12)); // Xbox  -> Home
  set(SC2_L3, bit(13));
  set(SC2_R3, bit(14));
  set(SC2_QAM, (r[15] & 0x01) != 0); // Share -> Capture
  set(SC2_LTRIGGER_CLICK, lt >= XBOX_TRIGGER_CLICK);
  set(SC2_RTRIGGER_CLICK, rt >= XBOX_TRIGGER_CLICK);

  // Hat: 1=N 2=NE 3=E 4=SE 5=S 6=SW 7=W 8=NW, 0/other = centred.
  switch (r[12] & 0x0F) {
    case 1: set(SC2_DPAD_UP, true); break;
    case 2: set(SC2_DPAD_UP, true); set(SC2_DPAD_RIGHT, true); break;
    case 3: set(SC2_DPAD_RIGHT, true); break;
    case 4: set(SC2_DPAD_DOWN, true); set(SC2_DPAD_RIGHT, true); break;
    case 5: set(SC2_DPAD_DOWN, true); break;
    case 6: set(SC2_DPAD_DOWN, true); set(SC2_DPAD_LEFT, true); break;
    case 7: set(SC2_DPAD_LEFT, true); break;
    case 8: set(SC2_DPAD_UP, true); set(SC2_DPAD_LEFT, true); break;
    default: break;
  }

  out.has_motion = false; // Xbox pads have no IMU
  out.valid = true;
  return true;
}

// Xbox rumble output report (HID report id 3, 8-byte body; id carried by the
// characteristic's Report Reference, not in the value). Layout per Bluepad32
// uni_hid_parser_xboxone.c xboxone_ff_report (minus transaction/id bytes):
//   [0] actuator mask: bit0 weak(right) bit1 strong(left) bit2 RT bit3 LT
//   [1] LT magnitude 0..100  [2] RT magnitude 0..100
//   [3] strong magnitude 0..100  [4] weak magnitude 0..100
//   [5] duration in 10 ms units  [6] start delay 10 ms  [7] loop count
inline void build_xbox_rumble(uint16_t left_speed, uint16_t right_speed, uint8_t out[8]) {
  const uint8_t strong = static_cast<uint8_t>(left_speed * 100u / 65535u);
  const uint8_t weak = static_cast<uint8_t>(right_speed * 100u / 65535u);
  uint8_t mask = 0;
  if (weak) mask |= 0x01;
  if (strong) mask |= 0x02;
  out[0] = mask;
  out[1] = 0; // left trigger motor: unused
  out[2] = 0; // right trigger motor: unused
  out[3] = strong;
  out[4] = weak;
  // ~200 ms per write; loop() refreshes while active and writes an explicit
  // zero report when it stops, so the pad never runs on by itself for long.
  out[5] = (mask ? 20 : 0);
  out[6] = 0;
  out[7] = 0;
}

} // namespace s2s
