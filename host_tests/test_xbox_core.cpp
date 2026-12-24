// Host test for xbox_core.h: g++ -std=c++17 -I firmware/core/include
#include <cassert>
#include <cstdio>
#include <cstring>
#include "xbox_core.h"

static void put16(uint8_t *r, int off, uint16_t v) {
  r[off] = v & 0xFF;
  r[off + 1] = v >> 8;
}

int main() {
  uint8_t r[16];
  std::memset(r, 0, sizeof(r));
  // Centred sticks, no buttons, hat centred.
  put16(r, 0, 32768); put16(r, 2, 32768); put16(r, 4, 32768); put16(r, 6, 32768);
  s2s::Sc2Input in;
  assert(s2s::parse_xbox(r, sizeof(r), in));
  assert(in.valid && !in.has_motion && in.buttons == 0);
  assert(in.lx == 0 && in.ly == 0 && in.rx == 0 && in.ry == 0);

  // Full left stick up-left: LX=0, LY=0 (up on Xbox = small Y).
  put16(r, 0, 0); put16(r, 2, 0);
  // A + LB + Xbox + L3, hat NE, LT full, RT half, Share.
  put16(r, 8, 1023); put16(r, 10, 512);
  r[12] = 2;
  put16(r, 13, (1 << 0) | (1 << 6) | (1 << 12) | (1 << 13));
  r[15] = 1;
  assert(s2s::parse_xbox(r, sizeof(r), in));
  assert(in.lx == -32768 && in.ly == 32767);
  assert(in.pressed(s2s::SC2_A) && in.pressed(s2s::SC2_LB));
  assert(in.pressed(s2s::SC2_STEAM) && in.pressed(s2s::SC2_L3));
  assert(in.pressed(s2s::SC2_DPAD_UP) && in.pressed(s2s::SC2_DPAD_RIGHT));
  assert(in.pressed(s2s::SC2_QAM));
  assert(in.pressed(s2s::SC2_LTRIGGER_CLICK) && in.pressed(s2s::SC2_RTRIGGER_CLICK));
  assert(in.lt == 32767);

  // Light trigger touch must not click ZL/ZR.
  std::memset(r, 0, sizeof(r));
  put16(r, 0, 32768); put16(r, 2, 32768); put16(r, 4, 32768); put16(r, 6, 32768);
  put16(r, 8, 100); put16(r, 10, 255);
  assert(s2s::parse_xbox(r, sizeof(r), in));
  assert(!in.pressed(s2s::SC2_LTRIGGER_CLICK) && !in.pressed(s2s::SC2_RTRIGGER_CLICK));

  // Too short.
  assert(!s2s::parse_xbox(r, 15, in));

  // Rumble report.
  uint8_t out[8];
  s2s::build_xbox_rumble(65535, 32768, out);
  assert(out[0] == 0x03 && out[3] == 100 && out[4] == 50 && out[5] == 20);
  s2s::build_xbox_rumble(0, 0, out);
  assert(out[0] == 0 && out[3] == 0 && out[4] == 0 && out[5] == 0);

  std::printf("xbox_core OK\n");
  return 0;
}
