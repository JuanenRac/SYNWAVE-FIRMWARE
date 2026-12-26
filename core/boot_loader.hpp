// SYNWAVE-FIRMWARE - the loader of a node: two signed images, one boot to confirm a new one, way back.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// An image is a header of 256 bytes and the program. Header: 0 "SWFW", 4 header version 1 (2), 6 family,
// 8 lowest and 9 highest board revision, 10 security counter (2), 12 version (major, minor, patch, 0),
// 16 length of the program (4), 20 load address (4), 32 SHA-256 of the program (32), 64 key number (4),
// 192 Ed25519 signature of bytes 0 to 191. No key is built in: whoever builds the loader gives the public ones.
// Only the decision is here; no chip is written and no jump is made.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "ed25519_verify.hpp"
#include "fault_log.hpp"
#include "sha256.hpp"

namespace synwave::firmware {

constexpr std::uint32_t kImageHeaderBytes = 256;
constexpr std::uint32_t kImageSignedBytes = 192;
constexpr std::uint32_t kConfirmMs = 60000;
constexpr unsigned kImageKeys = 2;  // the one in use and the spare

enum class Family : std::uint8_t { kPa = 1, kPowerSupply = 2, kFan = 3, kInput = 4 };

// The two zones of the program.
class ImageFlash {
public:
    virtual ~ImageFlash() = default;
    virtual std::uint32_t capacity() const = 0;  // of each zone
    virtual bool erase(int zone) = 0;
    virtual bool write(int zone, std::uint32_t at, const std::uint8_t* data, std::size_t length) = 0;
    virtual bool read(int zone, std::uint32_t at, std::uint8_t* data, std::size_t length) const = 0;
};

struct PublicKeys {
    std::uint8_t key[kImageKeys][32] = {};
    unsigned count = 0;  // the key number of a header is 1 to count

    // An empty slot (all zeros) is no key: nothing is ever checked against it.
    bool has(unsigned number) const {
        if (number < 1 || number > count || number > kImageKeys) return false;
        for (const std::uint8_t byte : key[number - 1]) {
            if (byte != 0) return true;
        }
        return false;
    }
};

struct ImageHeader {
    Family family = Family::kPa;
    std::uint8_t board_min = 0;
    std::uint8_t board_max = 0;
    std::uint16_t security_counter = 0;
    std::uint8_t major = 0, minor = 0, patch = 0;
    std::uint32_t length = 0;
    std::uint32_t key_number = 0;
    std::uint8_t digest[32] = {};
};

enum class ImageCheck { kOk, kNoImage, kSize, kSignature, kFamily, kOld, kRead };

inline bool parse_header(const std::uint8_t (&data)[kImageHeaderBytes], ImageHeader& out) {
    if (std::memcmp(data, "SWFW", 4) != 0 || load_le(data + 4, 2) != 1) return false;
    out.family = static_cast<Family>(data[6]);
    out.board_min = data[8];
    out.board_max = data[9];
    out.security_counter = static_cast<std::uint16_t>(load_le(data + 10, 2));
    out.major = data[12];
    out.minor = data[13];
    out.patch = data[14];
    out.length = static_cast<std::uint32_t>(load_le(data + 16, 4));
    std::memcpy(out.digest, data + 32, 32);
    out.key_number = static_cast<std::uint32_t>(load_le(data + 64, 4));
    return true;
}

struct BootState {
    std::uint32_t number = 0;
    std::uint16_t security_counter = 0;
    std::uint8_t active = 0;
    std::uint8_t trial = 0;  // 1: the other zone holds an image on trial
    std::uint8_t booted = 0;  // 1: that image has had its one boot
};

class BootLoader {
public:
    BootLoader(ImageFlash& flash, RecordStore& state, Family family, std::uint8_t board_revision, const PublicKeys& keys)
        : flash_(flash), store_(state), family_(family), revision_(board_revision), keys_(keys) {
        load();
    }

    // What runs after a reset: a zone, or -1 when no image is good and only an update can be taken.
    int boot() {
        load();
        running_ = -1;
        ImageHeader header;
        if (state_.trial != 0) {
            const int other = 1 - state_.active;
            if (state_.booted == 0 && check(other, header) == ImageCheck::kOk) {
                BootState next = state_;
                next.booted = 1;
                if (save(next)) return running_ = other;  // without the mark it could run for ever
            }
            BootState next = state_;
            next.trial = 0;
            next.booted = 0;
            save(next);
        }
        if (check(state_.active, header) == ImageCheck::kOk) return running_ = state_.active;
        const int other = 1 - state_.active;
        if (check(other, header) != ImageCheck::kOk) return -1;
        BootState next = state_;
        next.active = static_cast<std::uint8_t>(other);
        save(next);
        return running_ = other;
    }

    ImageCheck check(int zone, ImageHeader& header) const {
        std::uint8_t data[kImageHeaderBytes];
        if (!flash_.read(zone, 0, data, sizeof(data))) return ImageCheck::kRead;
        if (!parse_header(data, header)) return ImageCheck::kNoImage;
        if (header.length == 0 || header.length > flash_.capacity() - kImageHeaderBytes) return ImageCheck::kSize;
        if (!keys_.has(header.key_number) ||
            !ed25519::verify(data + kImageSignedBytes, data, kImageSignedBytes, keys_.key[header.key_number - 1])) {
            return ImageCheck::kSignature;
        }
        if (header.family != family_ || revision_ < header.board_min || revision_ > header.board_max) return ImageCheck::kFamily;
        if (header.security_counter < state_.security_counter) return ImageCheck::kOld;
        Sha256 hash;
        std::uint8_t block[256];
        for (std::uint32_t at = 0; at < header.length;) {
            const std::uint32_t take = header.length - at < sizeof(block) ? header.length - at : sizeof(block);
            if (!flash_.read(zone, kImageHeaderBytes + at, block, take)) return ImageCheck::kRead;
            hash.update(block, take);
            at += take;
        }
        char digest[65];
        for (unsigned i = 0; i < 32; ++i) std::snprintf(digest + 2 * i, 3, "%02x", header.digest[i]);
        return hash.hex() == digest ? ImageCheck::kOk : ImageCheck::kSignature;
    }

    // The keys that images are checked against from now on.
    void set_keys(const PublicKeys& keys) { keys_ = keys; }
    const PublicKeys& keys() const { return keys_; }

    // Marks the other zone to be tried at the next reset.
    bool activate() {
        ImageHeader header;
        if (pending() || check(target(), header) != ImageCheck::kOk) return false;
        BootState next = state_;
        next.active = static_cast<std::uint8_t>(1 - target());
        next.trial = 1;
        next.booted = 0;
        return save(next);
    }

    // Keeps the image on trial; only then does the security counter go up.
    bool confirm() {
        ImageHeader header;
        if (!pending() || check(running_, header) != ImageCheck::kOk) return false;
        BootState next = state_;
        next.active = static_cast<std::uint8_t>(running_);
        next.trial = 0;
        next.booted = 0;
        next.security_counter = header.security_counter;
        return save(next);
    }

    bool pending() const { return state_.trial != 0 && state_.booted != 0 && running_ == 1 - state_.active; }
    int running() const { return running_; }
    int target() const { return running_ < 0 ? 1 - state_.active : 1 - running_; }  // where a new image goes
    const BootState& state() const { return state_; }
    ImageFlash& flash() { return flash_; }

private:
    void load() {
        state_ = BootState{};
        for (unsigned slot = 0; slot < 2; ++slot) {
            std::uint8_t data[16];
            if (!store_.read(slot, data, sizeof(data)) || load_le(data + 12, 4) != crc32c(data, 12)) continue;
            const auto number = static_cast<std::uint32_t>(load_le(data, 4));
            if (number < state_.number) continue;
            state_ = {number, static_cast<std::uint16_t>(load_le(data + 4, 2)), static_cast<std::uint8_t>(data[6] & 1),
                      static_cast<std::uint8_t>(data[7] & 1), static_cast<std::uint8_t>(data[8] & 1)};
        }
    }

    // Two copies, written in turn: a cut while one is written leaves the other.
    bool save(BootState next) {
        next.number = state_.number + 1;
        std::uint8_t data[16] = {};
        store_le(data, 4, next.number);
        store_le(data + 4, 2, next.security_counter);
        data[6] = next.active;
        data[7] = next.trial;
        data[8] = next.booted;
        store_le(data + 12, 4, crc32c(data, 12));
        if (!store_.write(next.number & 1U, data, sizeof(data))) return false;
        state_ = next;
        return true;
    }

    ImageFlash& flash_;
    RecordStore& store_;
    Family family_;
    std::uint8_t revision_;
    PublicKeys keys_;
    BootState state_;
    int running_ = -1;
};

}  // namespace synwave::firmware
