// SYNWAVE-FIRMWARE - winning the address of a slot before saying anything else.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Two nodes with the same position would send the same identifier with different data, which the bus cannot
// arbitrate. So a node only sends a CLAIM, once per try, until nobody has contested it.

#pragma once

#include <cstdint>
#include <string>

#include "can_protocol.hpp"
#include "sha256.hpp"

namespace synwave::firmware {

constexpr std::uint32_t kClaimListenStepMs = 5;
constexpr std::uint32_t kClaimListenSlots = 64;
constexpr std::uint32_t kClaimGuardMs = 300;
constexpr std::uint32_t kClaimRetryMinMs = 20;
constexpr std::uint32_t kClaimRetryMaxMs = 340;
constexpr std::uint32_t kConflictPeriodMs = 2000;
constexpr std::uint32_t kConflictJitterMs = 500;
constexpr std::uint32_t kConflictQuietMs = 10000;

enum class Board { kPa, kDriver, kPowerSupply, kFan };
enum class AddressState { kListen, kClaiming, kOwned, kConflict };

struct Position {
    std::uint8_t address = 8;
    bool valid = false;
};

inline bool address_fits(Board board, std::uint8_t address) {
    const std::uint8_t set_position = address & 0x07;
    switch (board) {
        case Board::kPa:
            return address < 16 && set_position >= 1 && set_position <= 6;
        case Board::kDriver:
            return address == 7 || address == 15;
        case Board::kPowerSupply:
            return address > 16 && address < 31 && address != 23 && address != 24 && set_position >= 1 && set_position <= 6;
        case Board::kFan:
            return address == 23;
    }
    return false;
}

// The slot connector: bits 0 to 4 are the address and bit 5 the odd parity. Three reads must agree. A loose
// connector (all ones) and a short (all zeros) are both refused.
inline Position read_position(const std::uint8_t (&reads)[3], Board board) {
    Position position;
    position.address = board == Board::kPowerSupply ? 24 : 8;
    const std::uint8_t raw = reads[0] & 0x3F;
    if (raw != (reads[1] & 0x3F) || raw != (reads[2] & 0x3F)) return position;
    unsigned ones = 0;
    for (unsigned bit = 0; bit < 6; ++bit) ones += (raw >> bit) & 1U;
    if (ones % 2 == 0 || !address_fits(board, raw & 0x1F)) return position;
    position.address = raw & 0x1F;
    position.valid = true;
    return position;
}

// The first 6 bytes of the SHA-256 of the unique number of the chip, as they travel (little-endian).
inline std::uint64_t fingerprint_of(const std::string& chip_serial) {
    const std::string hex = sha256_hex(chip_serial);
    std::uint64_t value = 0;
    for (unsigned i = 0; i < 6; ++i) {
        const auto digit = [&](char c) { return static_cast<unsigned>(c <= '9' ? c - '0' : c - 'a' + 10); };
        value |= static_cast<std::uint64_t>(digit(hex[2 * i]) * 16 + digit(hex[2 * i + 1])) << (8 * i);
    }
    return value;
}

// Times are milliseconds of a clock that wraps. tick() tells when a CLAIM has to be sent, one attempt each;
// sent() reports how that attempt went.
class AddressClaim {
public:
    void start(const Position& position, std::uint64_t fingerprint, std::uint32_t now) {
        position_ = position;
        fingerprint_ = fingerprint;
        random_ = static_cast<std::uint32_t>(fingerprint ^ (fingerprint >> 32)) ^ now;
        if (random_ == 0) random_ = 1;
        pending_ = false;
        guarding_ = false;
        since_ = now;
        foreign_at_ = now;
        if (position.valid) {
            state_ = AddressState::kListen;
            wait_ = static_cast<std::uint32_t>(fingerprint % kClaimListenSlots) * kClaimListenStepMs;
        } else {
            state_ = AddressState::kConflict;  // a node without a position only says who it is
            wait_ = random_below(kConflictJitterMs + 1);
        }
    }

    bool tick(std::uint32_t now) {
        if (pending_) return false;
        const std::uint32_t passed = now - since_;
        switch (state_) {
            case AddressState::kListen:
                if (passed < wait_) return false;
                state_ = AddressState::kClaiming;
                return send();
            case AddressState::kClaiming:
                if (passed < wait_) return false;
                if (guarding_) {
                    state_ = AddressState::kOwned;
                    return false;
                }
                return send();
            case AddressState::kOwned:
                return false;
            case AddressState::kConflict:
                if (passed < wait_) return false;
                since_ = now;
                wait_ = kConflictPeriodMs + random_below(kConflictJitterMs + 1);
                return send();
        }
        return false;
    }

    void sent(bool ok, std::uint32_t now) {
        if (!pending_) return;
        pending_ = false;
        if (state_ != AddressState::kClaiming) return;
        since_ = now;
        guarding_ = ok;
        wait_ = ok ? kClaimGuardMs : kClaimRetryMinMs + random_below(kClaimRetryMaxMs - kClaimRetryMinMs + 1);
    }

    // A CLAIM with our address was heard. true when it is another node: we answer once, so that the other one
    // learns of us too (also while still listening, or it would win the slot alone), and go silent.
    bool heard(std::uint64_t other, std::uint32_t now) {
        if (other == fingerprint_) return false;
        foreign_at_ = now;
        if (!position_.valid || state_ == AddressState::kConflict) return true;
        state_ = AddressState::kConflict;
        since_ = now;
        wait_ = 0;
        pending_ = false;
        return true;
    }

    // The host asks for the claims again (order REQUEST_CLAIM). true when a CLAIM has to be sent now.
    bool requested(std::uint32_t now) {
        if (state_ == AddressState::kOwned) return true;
        if (state_ == AddressState::kConflict && position_.valid && now - foreign_at_ >= kConflictQuietMs) {
            start(position_, fingerprint_, now);
        }
        return false;
    }

    AddressState state() const { return state_; }
    bool owned() const { return state_ == AddressState::kOwned; }
    std::uint8_t address() const { return position_.address; }
    std::uint64_t fingerprint() const { return fingerprint_; }
    std::uint32_t random_below(std::uint32_t limit) {  // xorshift, seeded with the fingerprint and the clock
        random_ ^= random_ << 13;
        random_ ^= random_ >> 17;
        random_ ^= random_ << 5;
        return limit == 0 ? 0 : random_ % limit;
    }

private:
    bool send() {
        pending_ = true;
        return true;
    }

    Position position_;
    std::uint64_t fingerprint_ = 0;
    AddressState state_ = AddressState::kListen;
    std::uint32_t since_ = 0;
    std::uint32_t wait_ = 0;
    std::uint32_t foreign_at_ = 0;
    std::uint32_t random_ = 1;
    bool pending_ = false;
    bool guarding_ = false;
};

}  // namespace synwave::firmware
