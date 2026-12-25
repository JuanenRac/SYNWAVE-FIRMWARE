// SYNWAVE-FIRMWARE - the logic of an input module (MPX, AES3 or analogue audio) that sends its signal over Ethernet.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// SIMULATED: no converter, receiver or network is driven. What is here is the RTP packet with the state of the signal in
// it, the destination the unit gives (nothing is sent without one, and nothing is on from factory), the rules of the
// signal itself and the window a button press opens to pair. HTTPS and discovery are not written. The module has no part
// in the RF. The contract is a proposal.

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "node_config.hpp"

namespace synwave::firmware {

// The assembly of the board says what it is; 00 is one that was never set.
enum class Montage : std::uint8_t { Invalid = 0, Mpx = 1, Aes3 = 2, Audio = 3 };

inline Montage montage_of(unsigned straps) {
    return straps == 0x1 ? Montage::Mpx : straps == 0x2 ? Montage::Aes3 : straps == 0x3 ? Montage::Audio : Montage::Invalid;
}

constexpr std::uint8_t kSignalPresent = 1, kSignalLocked = 2, kSignalClipping = 4, kSignalCalibrated = 8,
                       kSignalTestTone = 16, kSignalNotPcm = 32;
constexpr std::uint16_t kRtpDefaultPort = 5004;
constexpr std::uint8_t kRtpPayloadType = 97;  // dynamic, L24
constexpr std::uint32_t kLockReturnMs = 500;
constexpr std::uint32_t kPairWindowMs = 60000;
constexpr std::uint32_t kPairEraseHoldMs = 10000;

// One millisecond of signal: 192 samples of one channel for the multiplex, 48 of two for audio.
inline std::size_t samples_per_packet(Montage montage) {
    return montage == Montage::Mpx ? 192 : montage == Montage::Invalid ? 0 : 96;
}
inline std::uint32_t timestamp_step(Montage montage) {
    return montage == Montage::Mpx ? 192 : montage == Montage::Invalid ? 0 : 48;
}

struct StreamSettings {
    bool enabled = false;  // nothing is sent from factory
    std::string destination;
    std::uint16_t port = kRtpDefaultPort;
    bool test_tone = false;
};

// A unicast IPv4 address and a port from 1024. Anything else is refused and changes nothing.
inline bool stream_allowed(const StreamSettings& settings) {
    std::uint32_t address = 0;
    if (!settings.enabled) return true;
    if (!parse_ipv4(settings.destination, address) || settings.port < 1024) return false;
    const std::uint32_t first = address >> 24;
    return first != 0 && first < 224 && address != 0xFFFFFFFFu;
}

// What the receiver or converter reads each millisecond.
struct InputReading {
    bool locked = false;   // the AES3 receiver or the sample clock
    bool parity_ok = true;
    bool valid_bit = true;
    bool pcm = true;
    bool signal = false;
    bool clipping = false;
};

struct Calibration {
    std::uint32_t full_scale_mv = 0;  // peak voltage of +-1.0
    std::uint32_t dev75_mv = 0;       // peak voltage of +-75 kHz; 0: not calibrated
    bool complete() const { return full_scale_mv != 0 && dev75_mv != 0; }
};

class InputNode {
public:
    // `ssrc` and `first_sequence` are new random numbers on every start.
    InputNode(Montage montage, std::uint32_t ssrc, std::uint16_t first_sequence)
        : montage_(montage), ssrc_(ssrc), sequence_(first_sequence) {}

    Montage montage() const { return montage_; }
    const StreamSettings& stream() const { return stream_; }
    void set_calibration(const Calibration& calibration) { calibration_ = calibration; }

    bool set_stream(const StreamSettings& settings) {
        if (montage_ == Montage::Invalid || !stream_allowed(settings)) return false;
        stream_ = settings;
        return true;
    }

    bool sending() const { return montage_ != Montage::Invalid && stream_.enabled; }

    // The state of the signal as the packet and the status say it, and whether the samples go or zeros do. After a
    // loss the signal comes back only after it has been good for 500 ms in a row.
    std::uint8_t flags(const InputReading& reading, std::uint32_t now_ms) {
        const bool good = reading.locked && (montage_ != Montage::Aes3 || (reading.parity_ok && reading.valid_bit && reading.pcm));
        if (!good) {
            usable_ = false;
            good_since_.reset();
            lost_ = true;
        } else if (!usable_) {
            if (!good_since_) good_since_ = now_ms;
            usable_ = !lost_ || now_ms - *good_since_ >= kLockReturnMs;
        }
        std::uint8_t out = 0;
        if (usable_ && reading.signal) out |= kSignalPresent;
        if (reading.locked) out |= kSignalLocked;
        if (reading.clipping) out |= kSignalClipping;
        if (montage_ != Montage::Mpx || calibration_.complete()) out |= kSignalCalibrated;
        if (stream_.test_tone) out |= kSignalTestTone;
        if (montage_ == Montage::Aes3 && reading.locked && !reading.pcm) out |= kSignalNotPcm;
        return out;
    }
    bool usable() const { return usable_; }

    // One packet of one millisecond; nothing when it is not to be sent. `samples` are 24 bit values; without a usable
    // signal (and without the test tone, made by the caller) zeros go, so that the receiver knows why there is silence.
    std::optional<std::vector<std::uint8_t>> packet(const std::vector<std::int32_t>& samples, const InputReading& reading,
                                                    std::uint32_t now_ms) {
        const std::uint8_t state = flags(reading, now_ms);
        if (!sending() || samples.size() != samples_per_packet(montage_)) return std::nullopt;
        std::vector<std::uint8_t> out;
        out.reserve(12 + 12 + samples.size() * 3);
        const auto put = [&out](std::uint32_t value, int bytes) {
            for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
        };
        put(0x90, 1);  // version 2 with an extension
        put(kRtpPayloadType, 1);
        put(sequence_++, 2);
        put(timestamp_, 4);
        put(ssrc_, 4);
        timestamp_ += timestamp_step(montage_);
        const bool silent = !usable_ && !stream_.test_tone;
        std::int32_t peak = 0;
        for (const std::int32_t sample : samples) {
            const std::int32_t value = silent ? 0 : sample > 0x7FFFFF ? 0x7FFFFF : sample < -0x800000 ? -0x800000 : sample;
            const std::int32_t size = value < 0 ? -(value + 1) : value;
            if (size > peak) peak = size;
        }
        // One byte header extension (RFC 8285): element 1 of 4 bytes, padded to two words.
        put(0xBEDE, 2);
        put(2, 2);
        put(0x13, 1);
        put(state, 1);
        put(static_cast<std::uint32_t>(montage_), 1);
        put(static_cast<std::uint32_t>(peak >> 7), 2);
        put(0, 3);
        for (const std::int32_t sample : samples) {
            const std::int32_t value = silent ? 0 : sample > 0x7FFFFF ? 0x7FFFFF : sample < -0x800000 ? -0x800000 : sample;
            put(static_cast<std::uint32_t>(value) & 0xFFFFFFu, 3);
        }
        ++packets_;
        return out;
    }
    std::uint64_t packets() const { return packets_; }

    // The button: a press opens 60 s in which one pairing is taken; held 10 s it erases the pairing.
    void button(std::uint32_t held_ms, std::uint32_t now_ms) {
        if (held_ms >= kPairEraseHoldMs) {
            key_.clear();
            window_.reset();
        } else {
            window_ = now_ms;
        }
    }
    // `new_key` is a 256 bit random key as 64 hexadecimal digits, made by the platform. True once per window.
    bool pair(const std::string& new_key, std::uint32_t now_ms) {
        if (!window_ || now_ms - *window_ >= kPairWindowMs || new_key.size() != 64 || !only_of(new_key, "")) return false;
        key_ = new_key;
        window_.reset();
        return true;
    }
    bool paired() const { return !key_.empty(); }
    // Every request but the identity needs the key of the pairing. The whole key is always compared.
    bool authorised(const std::string& key) const {
        if (key_.empty() || key.size() != key_.size()) return false;
        unsigned different = 0;
        for (std::size_t i = 0; i < key.size(); ++i) different |= static_cast<unsigned>(key[i] ^ key_[i]);
        return different == 0;
    }

private:
    Montage montage_;
    std::uint32_t ssrc_;
    std::uint16_t sequence_;
    std::uint32_t timestamp_ = 0;
    std::uint64_t packets_ = 0;
    StreamSettings stream_;
    Calibration calibration_;
    bool usable_ = false;
    bool lost_ = false;
    std::optional<std::uint32_t> good_since_;
    std::optional<std::uint32_t> window_;
    std::string key_;
};

}  // namespace synwave::firmware
