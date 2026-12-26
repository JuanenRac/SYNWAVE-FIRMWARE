// SYNWAVE-FIRMWARE - what an input module does to the samples before it sends them: gain and direct component.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Whole numbers only per sample. The samples are 24 bit values.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace synwave::firmware {

constexpr int kGainMinDb = -20;
constexpr int kGainMaxDb = 20;
constexpr std::int32_t kUnityGain = 65536;  // gains are in 1/65536
constexpr std::uint32_t kGainFadeMs = 50;
constexpr std::uint32_t kDcWindowSamples = 1920000;  // 10 s at 192 kHz

inline std::int32_t gain_of_db(int db) {
    return static_cast<std::int32_t>(std::lround(std::pow(10.0, db / 20.0) * kUnityGain));
}

inline std::int32_t clip_24(std::int64_t value, bool& clipped) {
    if (value > 0x7FFFFF) {
        clipped = true;
        return 0x7FFFFF;
    }
    if (value < -0x800000) {
        clipped = true;
        return -0x800000;
    }
    return static_cast<std::int32_t>(value);
}

// A gain that moves to a new value over 50 ms, in one step per packet of 1 ms.
class GainRamp {
public:
    void set_db(int db) {
        target_ = gain_of_db(db);
        const std::int32_t way = target_ > now_ ? target_ - now_ : now_ - target_;
        step_ = way / static_cast<std::int32_t>(kGainFadeMs) + 1;
    }
    void apply(std::vector<std::int32_t>& samples, bool& clipped) {
        if (now_ < target_) now_ = now_ + step_ > target_ ? target_ : now_ + step_;
        if (now_ > target_) now_ = now_ - step_ < target_ ? target_ : now_ - step_;
        if (now_ == kUnityGain) return;
        for (std::int32_t& sample : samples) sample = clip_24(static_cast<std::int64_t>(sample) * now_ / kUnityGain, clipped);
    }
    std::int32_t now() const { return now_; }

private:
    std::int32_t now_ = kUnityGain;
    std::int32_t target_ = kUnityGain;
    std::int32_t step_ = 0;
};

// Takes the direct component of the multiplex away: the mean of the last whole window of 10 s is subtracted, and the
// correction moves towards it by one count per sample at most, so that it never clicks.
class DcRemover {
public:
    explicit DcRemover(std::uint32_t window = kDcWindowSamples) : window_(window) {}

    void apply(std::vector<std::int32_t>& samples, bool& clipped) {
        for (std::int32_t& sample : samples) {
            sum_ += sample;
            if (++count_ == window_) {
                target_ = static_cast<std::int32_t>(sum_ / static_cast<std::int64_t>(window_));
                sum_ = 0;
                count_ = 0;
            }
            if (correction_ < target_) ++correction_;
            if (correction_ > target_) --correction_;
            sample = clip_24(static_cast<std::int64_t>(sample) - correction_, clipped);
        }
    }
    std::int32_t correction() const { return correction_; }

private:
    std::uint32_t window_;
    std::uint32_t count_ = 0;
    std::int64_t sum_ = 0;
    std::int32_t target_ = 0;
    std::int32_t correction_ = 0;
};

}  // namespace synwave::firmware
