// Wired Pro Controller 2 (057E:2069): descriptors, replies and the pairing exchange.
//
// From https://github.com/nyaadesu/8bitdo-2c-switch2-wake (wake/register.c). The protocol, the reply contents and the
// descriptors come from Pico-NS2-Waker (https://github.com/david419kr/Pico-NS2-Waker), by way of
// https://github.com/DoorWarning/DS5Dongle_switch2, and are used under this license:
//
// MIT License. Copyright (c) 2026 david419kr
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation the
// rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to the following conditions: The above copyright
// notice and this permission notice shall be included in all copies or substantial portions of the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
// TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
#pragma once
#include <cstdint>

namespace puckbox::pro2 {
using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
constexpr u32 REPLY_MAX = 80;

// What the console told us while registering, and what we tell it.
struct State {
    u8 own[6];      // our Bluetooth address, little-endian
    u8 info[18];    // first bytes of DEVICE_INFO with our serial number
    u8 console[6], ltk[16];
    bool have_console = false, have_ltk = false, confirmed = false, finalized = false;
};

static const u8 DEVICE[18] = {18, 1, 0x00, 0x02, 0xEF, 0x02, 0x01, 64, 0x7E, 0x05, 0x69, 0x20, 0x00, 0x02, 1, 2, 3, 1};
static const u8 HID_REPORT[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x05, 0x05, 0xff, 0x09, 0x01,
    0x15, 0x00, 0x26, 0xff, 0x00, 0x95, 0x3f, 0x75, 0x08, 0x81, 0x02,
    0x85, 0x09, 0x09, 0x01, 0x95, 0x02, 0x81, 0x02, 0x05, 0x09, 0x19, 0x01,
    0x29, 0x15, 0x25, 0x01, 0x95, 0x15, 0x75, 0x01, 0x81, 0x02, 0x95, 0x01,
    0x75, 0x03, 0x81, 0x03, 0x05, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x30,
    0x09, 0x31, 0x09, 0x33, 0x09, 0x35, 0x26, 0xff, 0x0f, 0x95, 0x04, 0x75,
    0x0c, 0x81, 0x02, 0xc0, 0x05, 0xff, 0x09, 0x02, 0x26, 0xff, 0x00, 0x95,
    0x34, 0x75, 0x08, 0x81, 0x02, 0x85, 0x02, 0x09, 0x01, 0x95, 0x3f, 0x91,
    0x02, 0xc0,
};
static const u8 CONFIG[] = {
    9, 2, 64, 0, 2, 1, 0, 0xC0, 250,
    9, 4, 0, 0, 2, 3, 0, 0, 0,   9, 0x21, 0x11, 0x01, 0, 1, 0x22, sizeof HID_REPORT, 0,
    7, 5, 0x81, 3, 64, 0, 4,     7, 5, 0x01, 3, 64, 0, 4,
    9, 4, 1, 0, 2, 0xFF, 0, 0, 0,
    7, 5, 0x02, 2, 64, 0, 0,     7, 5, 0x82, 2, 64, 0, 0,
};
static const u8 DEVICE_INFO[37] = {
    0x01, 0x00, 'H', 'E', 'K', '1', '0', '0', '0', '0', '2', '2', '0', '8', '9', '6', 0x00, 0x00,
    0x7e, 0x05, 0x69, 0x20, 0x01, 0x06, 0x01, 0x23, 0x23, 0x23, 0xa0, 0xa0, 0xa0, 0xe6, 0xe6, 0xe6,
    0x32, 0x32, 0x32,
};
static const u8 VENDOR_INFO[10] = {0x02, 0x01, 0x04, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x02, 0x03};
static const u8 KEY_B1[16] = {0x5c, 0xf6, 0xee, 0x79, 0x2c, 0xdf, 0x05, 0xe1, 0xba, 0x2b, 0x63, 0x25, 0xc4, 0x1a, 0x5f, 0x10};
static const u8 STICKS[0x28] = {
    0x01, 0xad, 0xd9, 0x9a, 0x55, 0x56, 0x65, 0xa0, 0x00, 0x0a, 0xa0, 0x00, 0x0a, 0xe2, 0x20, 0x0e,
    0xe2, 0x20, 0x0e, 0x9a, 0xad, 0xd9, 0x9a, 0xad, 0xd9, 0x0a, 0xa5, 0x50, 0x0a, 0xa5, 0x50, 0x2f,
    0xf6, 0x62, 0x2f, 0xf6, 0x62, 0x0a, 0xff, 0xff,
};
static const u8 STICK_LEFT[9] = {0xaa, 0x27, 0x82, 0x6a, 0x96, 0x5f, 0x33, 0x66, 0x62};
static const u8 STICK_RIGHT[9] = {0x4e, 0x98, 0x84, 0xee, 0xa5, 0x65, 0x4c, 0x06, 0x64};
static const u8 FACTORY_KEY[16] = {0x8c, 0xce, 0xda, 0x41, 0x5e, 0xff, 0x4a, 0x3b, 0xa9, 0x91, 0xde, 0x3b, 0x62, 0x57, 0x0a, 0xbb};
static const u8 MOTION[12] = {0xd5, 0x30, 0xa3, 0xb9, 0x96, 0x95, 0xdc, 0x3d, 0x59, 0x3b, 0x1d, 0x41};
static const u8 BOARD_SERIAL[17] = {'1', '7', '1', '5', '2', '5', '2', '8', 'L', 'D', '1', '7', '4', '3', '1', '0', '1'};
static const u8 BOARD_20[4] = {0x01, 0x02, 0x02, 0x02};
static const u8 BOARD_30[10] = {0x03, 0x02, 0x04, 0x01, 0x05, 0x02, 0x06, 0x02, 0x07, 0x02};
static const u8 USER[8] = {0x02, 0x00, 0x02, 0x00, 0x01, 0x00, 0x11, 0x03};
static const u8 SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16,
};

static inline void copy(u8 *to, const u8 *from, u32 n) { while (n--) *to++ = *from++; }
static inline void clear(void *to, u32 n) { for (u8 *p = static_cast<u8 *>(to); n--; p++) *p = 0; }
static inline u32 get32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }
static inline void put32(u8 *p, u32 v) { for (int i = 0; i < 4; i++) p[i] = v >> 8 * i; }

static inline void console_is(State &s, const u8 *address)
{
    u32 all = 0xFF, any = 0;
    for (u32 i = 0; i < 6; i++) {
        all &= address[i];
        any |= address[i];
    }
    if (any && all != 0xFF) {
        copy(s.console, address, 6);
        s.have_console = true;
    }
}

// A serial number of this board's own: eight digits from its address, behind HEK100.
static inline void name_it(State &s)
{
    u32 n = s.own[0] | s.own[1] << 8 | s.own[2] << 16;
    copy(s.info, DEVICE_INFO, sizeof s.info);
    for (int i = 7; i >= 0; i--, n /= 10)
        s.info[8 + i] = '0' + n % 10;
}

static inline void flash_block(const State &s, u32 at, u8 out[64])
{
    int erased = at == 0x13060 || at == 0x1FC000 || at == 0x1FC040 || at == 0x1FC080;
    int blank = at == 0x13000 || at == 0x13040 || at == 0x13080 || at == 0x130C0 || at == 0x1FB000 || erased;
    for (u32 i = 0; i < 64; i++)
        out[i] = blank ? 0xFF : 0;
    if (at == 0x13000) {
        copy(out, DEVICE_INFO, sizeof DEVICE_INFO);
        copy(out, s.info, sizeof s.info);
        out[0x10] = out[0x11] = 0xFF;
    } else if (at == 0x13040) {
        copy(out, FACTORY_KEY, sizeof FACTORY_KEY);
    } else if (at == 0x13080 || at == 0x130C0) {
        copy(out, STICKS, sizeof STICKS);
        copy(out + 0x28, at == 0x13080 ? STICK_LEFT : STICK_RIGHT, 9);
    } else if (at == 0x13100) {
        copy(out + 12, MOTION, sizeof MOTION);
    } else if (at == 0x13E00) {
        copy(out, BOARD_SERIAL, sizeof BOARD_SERIAL);
        copy(out + 0x20, BOARD_20, sizeof BOARD_20);
        copy(out + 0x30, BOARD_30, sizeof BOARD_30);
    } else if (at == 0x1FB000) {
        copy(out, USER, sizeof USER);
    }
}

static inline u8 xtime(u8 v)
{
    return (u8)(v << 1 ^ (v & 0x80 ? 0x1B : 0));
}

/* key and block are taken last byte first, as the console sends them. The result goes back as AES gives it. */
static inline void prove(const u8 *key, const u8 *block, u8 *out)
{
    u8 rk[16], s[16], t[16], rcon = 1;
    for (int i = 0; i < 16; i++) {
        rk[i] = key[15 - i];
        s[i] = block[15 - i] ^ rk[i];
    }
    for (int round = 1; round <= 10; round++) {
        for (int i = 0; i < 16; i++)
            t[i] = SBOX[s[((i >> 2) + (i & 3)) * 4 % 16 + (i & 3)]];
        if (round < 10)
            for (int c = 0; c < 16; c += 4) {
                u8 *p = t + c, all = p[0] ^ p[1] ^ p[2] ^ p[3], first = p[0];
                p[0] ^= all ^ xtime(p[0] ^ p[1]);
                p[1] ^= all ^ xtime(p[1] ^ p[2]);
                p[2] ^= all ^ xtime(p[2] ^ p[3]);
                p[3] ^= all ^ xtime(p[3] ^ first);
            }
        rk[0] ^= SBOX[rk[13]] ^ rcon;
        rk[1] ^= SBOX[rk[14]];
        rk[2] ^= SBOX[rk[15]];
        rk[3] ^= SBOX[rk[12]];
        for (int i = 4; i < 16; i++)
            rk[i] ^= rk[i - 4];
        rcon = xtime(rcon);
        for (int i = 0; i < 16; i++)
            s[i] = t[i] ^ rk[i];
    }
    for (int i = 0; i < 16; i++)
        out[i] = s[i];
}

/* A request: command, 0x91, transport, subcommand, length (2), 0, 0, data. The reply: command, 0x01, transport,
 * subcommand, 0, 0xF8, 0, 0, data. Returns the reply's length, or 0 if this is no request. */
inline u32 answer(State &s, const u8 *q, u32 size, u8 *out)
{
    if (size < 8 || q[1] != 0x91)
        return 0;
    u32 command = q[0], sub = q[3], arg = size > 8 ? q[8] : 0, total = 8;
    clear(out, REPLY_MAX);
    out[0] = command;
    out[1] = 1;
    out[2] = q[2];
    out[3] = sub;
    out[5] = 0xF8;
    u8 *data = out + 8;
    if (command == 0x01 && sub == 0x0C) {
        put32(data, 0x10501261);
        total = 12;
    } else if (command == 0x02 && size >= 16) {           /* flash access */
        u32 at = get32(q + 12);
        if (sub == 0x01) {
            data[0] = 0x40;
            put32(data + 4, at);
            flash_block(s, at, data + 8);
            total = 0x50;
        } else if (sub == 0x04) {
            u8 block[64];
            u32 offset = at & 63, length = q[8] < 64 ? q[8] : 64;
            flash_block(s, at & ~63u, block);
            put32(data, length);
            put32(data + 4, at);
            copy(data + 8, block + offset, length < 64 - offset ? length : 64 - offset);
            total = 16 + length;
        } else if (sub == 0x02 || sub == 0x05) {
            copy(data, q + 8, 8);
            total = 16;
        } else if (sub == 0x03) {
            out[5] = 0x78;
            copy(data, q + 8, 4);
            total = 12;
        }
    } else if (command == 0x03) {
        if (sub == 0x0D && size >= 16)                    /* 01 00, then the console's address */
            console_is(s, q + 10);
        if (sub == 0x03 || sub == 0x0D || sub == 0x0F) {
            data[0] = sub == 0x0F ? 5 : sub == 0x0D ? 1 : size > 8 ? arg : 1;
            total = 12;
        }
    } else if (command == 0x07 && sub == 0x01) {
        total = 9;
    } else if (command == 0x0B && (sub == 0x03 || sub == 0x04 || sub == 0x06)) {   /* battery */
        if (sub == 0x03) {
            data[0] = 0xD8;
            data[1] = 0x0E;
        } else if (sub == 0x04) {
            data[0] = 0x34;
            data[2] = 0x83;
        } else {
            data[0] = 0x11;
        }
        total = 12;
    } else if (command == 0x0C) {                         /* features */
        total = 12;
        if (sub == 0x01) {
            data[4] = arg & 0x01 ? 7 : 0;
            data[5] = arg & 0x02 ? 7 : 0;
            data[6] = arg & 0x04 ? 1 : 0;
            data[8] = arg & 0x10 ? 1 : 0;
            data[9] = arg & 0x20 ? 3 : 0;
            total = 20;
        } else if (sub == 0x06) {
            data[4] = 0x02;
            data[9] = 0x50;
            total = 48;
        }
    } else if (command == 0x10 && sub == 0x01) {          /* firmware version */
        static const u8 VERSION[12] = {0x02, 0x01, 0x04, 0x02, 0x0c, 0, 0, 0, 0, 0x02, 0x03, 0};
        copy(data, VERSION, sizeof VERSION);
        total = 20;
    } else if (command == 0x11 && sub == 0x01) {
        data[0] = 3;
        total = 12;
    } else if (command == 0x11 && sub == 0x03) {
        static const u8 DATA[29] = {
            0x01, 0xc0, 0x03, 0x00, 0x00, 0xe7, 0xd0, 0x1c, 0x3b, 0x79, 0x22, 0xa0, 0x3a, 0x0a, 0xe8,
            0x9c, 0x42, 0x58, 0xa0, 0x0b, 0x42, 0x0a, 0xe8, 0x9c, 0x41, 0x58, 0xa0, 0x0b, 0x41,
        };
        copy(data, DATA, sizeof DATA);
        total = 37;
    } else if (command == 0x15) {                         /* pairing */
        data[0] = 1;
        total = 9;
        if (sub == 0x01) {                                /* addresses: ours is what the console remembers */
            data[1] = 4;
            data[2] = 1;
            for (u32 i = 0; i < 6; i++)
                data[3 + i] = s.own[i];
            total = 17;
        } else if (sub == 0x04) {                         /* key = console's half XOR ours */
            if (size >= 25 && !arg) {
                for (u32 i = 0; i < 16; i++)
                    s.ltk[i] = q[9 + i] ^ KEY_B1[i];
                s.have_ltk = 1;
            }
            copy(data + 1, KEY_B1, 16);
            total = 25;
        } else if (sub == 0x02) {                         /* prove that we have the key */
            if (s.have_ltk && size >= 25 && !arg) {
                prove(s.ltk, q + 9, data + 1);
                s.confirmed = 1;
            }
            total = 25;
        } else if (sub == 0x03) {
            s.finalized = s.confirmed;
        }
    } else if (command == 0x16 && sub == 0x01) {
        total = 32;
    } else if (command == 0x18 && sub == 0x01) {
        static const u8 DATA[8] = {0x00, 0x00, 0x40, 0xf0, 0x00, 0x00, 0x60, 0x00};
        copy(data, DATA, sizeof DATA);
        total = 16;
    }
    return total;                                        /* 8: a plain acknowledgement */
}

// The two vendor IN requests a console makes on endpoint 0. Returns the reply length, 0 if unknown.
inline u32 vendor_in(const State &s, u8 request, u8 *out)
{
    if (request == 0x03) {
        for (u32 i = 0; i < 64; i++)
            out[i] = i < sizeof s.info ? s.info[i] : i < sizeof DEVICE_INFO ? DEVICE_INFO[i] : 0xFF;
        return 64;
    }
    if (request == 0x02) {
        copy(out, VENDOR_INFO, sizeof VENDOR_INFO);
        copy(out + 10, s.own, 6);
        return 16;
    }
    return 0;
}

} // namespace puckbox::pro2
