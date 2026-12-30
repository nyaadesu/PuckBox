// Turns accelerometer and gyro samples into the Pro Controller 2's 30 byte motion block, which carries the
// controller's orientation as a quaternion.
//
// Changed from PicoSwitch2 (https://github.com/notsosaelin/PicoSwitch2, Apache License 2.0): the block layout,
// orientation packing and acceleration scale come from firmware/src/motion/ns2_ds5_motion.c and
// ns2_motion_pdu.c. Rewritten in C++, reduced to what PuckBox needs, with a simpler gyro drift correction.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

#include "gamepad.hpp"

namespace puckbox {

class MotionEncoder {
public:
    void reset() { *this = MotionEncoder(); }

    // Take one sample. Call for every report from the controller.
    void update(const Motion &m)
    {
        const uint32_t elapsed = m.time_us - last_us_;
        const bool usable = started_ && elapsed > 0 && elapsed < 100000;
        if (started_ && elapsed == 0)
            return; // the same sample again
        last_us_ = m.time_us;
        started_ = true;
        std::memcpy(accel_, m.accel, sizeof accel_);
        if (!usable)
            return;

        // Drift correction: a controller lying still should read no rotation.
        bool still = true;
        for (int i = 0; i < 3; i++)
            still &= std::fabs(m.gyro[i] - bias_[i]) < 2.0f && std::fabs(m.gyro[i] - last_gyro_[i]) < 0.5f;
        still_us_ = still ? still_us_ + elapsed : 0;
        for (int i = 0; i < 3; i++) {
            last_gyro_[i] = m.gyro[i];
            if (still_us_ > 500000)
                bias_[i] += (m.gyro[i] - bias_[i]) * 0.01f;
        }

        const float half = 0.5f * elapsed * 1e-6f * 0.01745329252f;
        const float x = q_[0], y = q_[1], z = q_[2], w = q_[3];
        const float ox = (m.gyro[0] - bias_[0]) * half, oy = (m.gyro[1] - bias_[1]) * half,
                    oz = (m.gyro[2] - bias_[2]) * half;
        q_[0] += w * ox + y * oz - z * oy;
        q_[1] += w * oy - x * oz + z * ox;
        q_[2] += w * oz + x * oy - y * ox;
        q_[3] += -x * ox - y * oy - z * oz;
        const float n = std::sqrt(q_[0] * q_[0] + q_[1] * q_[1] + q_[2] * q_[2] + q_[3] * q_[3]);
        for (float &v : q_)
            v /= n;

        // The block counts time in 1.25 ms ticks.
        tick_remainder_ += elapsed;
        const uint32_t ticks = tick_remainder_ / 1250;
        tick_remainder_ %= 1250;
        tick_ = (tick_ + ticks) & 0x0FFF;
        pending_ticks_ += ticks;
    }

    // The block for the next report to the console.
    void build(uint8_t (&out)[30])
    {
        std::memset(out, 0, sizeof out);
        if (pending_ticks_) { // without a new sample the block repeats unchanged
            count_ = pending_ticks_ > 15 ? 15 : pending_ticks_;
            pending_ticks_ = 0;
            sent_tick_ = tick_;
        }
        const uint16_t timing = count_ << 12 | sent_tick_;
        out[0] = timing;
        out[1] = timing >> 8;
        out[3] = 0x0C; // temperature

        // Three of the four components are sent. The one left out is the largest, and it only changes when one
        // of the others no longer fits in +-1/sqrt(2). Order here is w, x, y, z.
        constexpr float LIMIT = 0.70710678f;
        const float wire[4] = {q_[3], q_[0], q_[1], q_[2]};
        for (int i = 0; i < 4; i++)
            if (i != omitted_ && std::fabs(wire[i]) > LIMIT) {
                omitted_ = 0;
                for (int j = 1; j < 4; j++)
                    if (std::fabs(wire[j]) > std::fabs(wire[omitted_]))
                        omitted_ = j;
                break;
            }
        const float sign = wire[omitted_] < 0 ? -1 : 1;
        const uint32_t a = pack(wire[(omitted_ + 1) & 3] * sign, 26);
        const uint32_t b = pack(wire[(omitted_ + 2) & 3] * sign, 25);
        const uint32_t c = pack(wire[(omitted_ + 3) & 3] * sign, 24) | static_cast<uint32_t>(omitted_) << 24;
        put24(out + 5, a);
        out[8] = a >> 24 & 3;
        put24(out + 9, b);
        out[12] = b >> 24 & 3;
        put24(out + 13, c);
        out[4] = c >> 24 & 3;

        for (int i = 0; i < 3; i++) {
            const float counts = std::fmax(-32768.0f, std::fmin(32767.0f, accel_[i] * 4096));
            const int32_t v = static_cast<int32_t>(counts) * 68963; // about 1.05 in 16.16 fixed point
            std::memcpy(out + 16 + 4 * i, &v, 4);                   // both ends are little-endian
        }
        out[29] = 0x02;
    }

    const float *orientation() const { return q_; } // x, y, z, w

private:
    static uint32_t pack(float v, int bits)
    {
        const uint32_t top = (1u << bits) - 1;
        const float scaled = (v * 0.70710678f + 0.5f) * static_cast<float>(1u << bits);
        return scaled <= 0 ? 0 : scaled >= static_cast<float>(top) ? top : static_cast<uint32_t>(scaled + 0.5f);
    }
    static void put24(uint8_t *p, uint32_t v) { p[0] = v, p[1] = v >> 8, p[2] = v >> 16; }

    float q_[4] = {0, 0, 0, 1}, accel_[3] = {0, 0, 1}, bias_[3] = {0, 0, 0}, last_gyro_[3] = {0, 0, 0};
    uint32_t last_us_ = 0, still_us_ = 0, tick_remainder_ = 0, pending_ticks_ = 0;
    uint16_t tick_ = 0, sent_tick_ = 0, count_ = 1;
    int omitted_ = 0;
    bool started_ = false;
};

} // namespace puckbox
