// SYNWAVE-FIRMWARE - SIMULATED flash, signer and host side of an update, for the tests and the simulator.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Nothing here writes a chip. The signer makes throwaway keys on the spot so that a test can build images; it
// is not constant time and must never hold a real key. Real images are signed with tools/sign_firmware.mjs.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <random>
#include <vector>

#include "sim_can.hpp"

namespace synwave::firmware {

// One budget of writes for flash and records: when it runs out the power is cut in the middle of a write.
struct SimPower {
    long writes_left = -1;  // -1: the power stays
    bool cut = false;

    // How much of a write of `length` bytes reaches the memory.
    std::size_t allow(std::size_t length) {
        if (cut) return 0;
        if (writes_left < 0) return length;
        if (writes_left-- > 0) return length;
        cut = true;
        return length / 2;
    }
    void restore() {
        cut = false;
        writes_left = -1;
    }
};

struct SimRecords : RecordStore {
    explicit SimRecords(SimPower* power_supply = nullptr) : power(power_supply) {}
    bool read(unsigned slot, std::uint8_t* out, std::size_t length) const override {
        const auto found = slots.find(slot);
        if (found == slots.end() || found->second.size() != length) return false;
        std::memcpy(out, found->second.data(), length);
        return true;
    }
    bool write(unsigned slot, const std::uint8_t* data, std::size_t length) override {
        const std::size_t done = power != nullptr ? power->allow(length) : length;
        if (done == 0) return false;
        std::vector<std::uint8_t>& record = slots[slot];
        record.resize(length, 0xFF);
        std::memcpy(record.data(), data, done);
        return done == length;
    }
    std::map<unsigned, std::vector<std::uint8_t>> slots;
    SimPower* power;
};

// Behaves like NOR flash: a byte is written once after an erase.
struct SimFlash : ImageFlash {
    explicit SimFlash(SimPower* power_supply = nullptr, std::uint32_t size = 64 * 1024)
        : power(power_supply), zones{std::vector<std::uint8_t>(size, 0xFF), std::vector<std::uint8_t>(size, 0xFF)} {}
    std::uint32_t capacity() const override { return static_cast<std::uint32_t>(zones[0].size()); }
    bool erase(int zone) override {
        if (power != nullptr && power->allow(1) == 0) return false;
        zones[zone].assign(zones[zone].size(), 0xFF);
        return true;
    }
    bool write(int zone, std::uint32_t at, const std::uint8_t* data, std::size_t length) override {
        if (at > capacity() || length > capacity() - at) return false;
        const std::size_t done = power != nullptr ? power->allow(length) : length;
        for (std::size_t i = 0; i < done; ++i) zones[zone][at + i] &= data[i];
        return done == length;
    }
    bool read(int zone, std::uint32_t at, std::uint8_t* data, std::size_t length) const override {
        if (at > capacity() || length > capacity() - at) return false;
        std::memcpy(data, zones[zone].data() + at, length);
        return true;
    }
    SimPower* power;
    std::vector<std::uint8_t> zones[2];
};

struct SimKey {
    std::uint8_t seed[32] = {};
    std::uint8_t open[32] = {};  // the public half
    std::uint8_t scalar[32] = {};
    std::uint8_t prefix[32] = {};

    SimKey() {
        std::random_device random;
        for (std::uint8_t& byte : seed) byte = static_cast<std::uint8_t>(random());
        std::uint8_t hash[64];
        ed25519::sha512(seed, sizeof(seed), hash);
        std::memcpy(scalar, hash, 32);
        std::memcpy(prefix, hash + 32, 32);
        scalar[0] &= 248;
        scalar[31] &= 127;
        scalar[31] |= 64;
        ed25519::detail::gf point[4];
        ed25519::detail::scalarbase(point, scalar);
        ed25519::detail::pack(open, point);
    }

    // RFC 8032.
    void sign(const std::uint8_t* message, std::size_t length, std::uint8_t* signature) const {
        using namespace ed25519::detail;
        std::uint8_t r[64];
        std::uint8_t k[64];
        ed25519::sha512(prefix, 32, message, length, nullptr, 0, r);
        reduce(r);
        gf point[4];
        scalarbase(point, r);
        pack(signature, point);
        ed25519::sha512(signature, 32, open, 32, message, length, k);
        reduce(k);
        std::int64_t x[64] = {};
        for (int i = 0; i < 32; ++i) x[i] = r[i];
        for (int i = 0; i < 32; ++i) {
            for (int j = 0; j < 32; ++j) x[i + j] += static_cast<std::int64_t>(k[i]) * scalar[j];
        }
        modL(signature + 32, x);
    }

    PublicKeys keys() const {
        PublicKeys out;
        std::memcpy(out.key[0], open, 32);
        out.count = 1;
        return out;
    }
};

struct SimImage {
    Family family = Family::kFan;
    std::uint8_t major = 0;
    std::uint8_t minor = 0;
    std::uint16_t security_counter = 1;
    std::uint32_t program_bytes = 1000;
    std::uint8_t board_min = 1;
    std::uint8_t board_max = 3;
};

inline std::vector<std::uint8_t> sim_image(const SimImage& spec, const SimKey& key) {
    std::vector<std::uint8_t> image(kImageHeaderBytes + spec.program_bytes, 0);
    for (std::uint32_t i = 0; i < spec.program_bytes; ++i) {
        image[kImageHeaderBytes + i] = static_cast<std::uint8_t>(i * 31 + spec.minor);
    }
    std::memcpy(image.data(), "SWFW", 4);
    store_le(image.data() + 4, 2, 1);
    image[6] = static_cast<std::uint8_t>(spec.family);
    image[8] = spec.board_min;
    image[9] = spec.board_max;
    store_le(image.data() + 10, 2, spec.security_counter);
    image[12] = spec.major;
    image[13] = spec.minor;
    store_le(image.data() + 16, 4, spec.program_bytes);
    Sha256 hash;
    hash.update(image.data() + kImageHeaderBytes, spec.program_bytes);
    const std::string hex = hash.hex();
    for (unsigned i = 0; i < 32; ++i) image[32 + i] = static_cast<std::uint8_t>(std::stoul(hex.substr(2 * i, 2), nullptr, 16));
    store_le(image.data() + 64, 4, 1);
    key.sign(image.data(), kImageSignedBytes, image.data() + kImageSignedBytes);
    return image;
}

// The host side of an update over the SIMULATED bus. `advance` moves the bus one millisecond.
class SimUpdater {
public:
    SimUpdater(SimHost& host, std::uint8_t address, std::function<void()> advance)
        : host_(host), address_(address), advance_(std::move(advance)) {}

    // The result of one operation, or -1 without an answer after three tries.
    int control(FwOperation operation, std::uint8_t first = 0, std::uint8_t second = 0, std::uint8_t third = 0, std::uint32_t value = 0) {
        CanFrame frame = make_frame(Msg::kFwControl, address_);
        frame.data[0] = static_cast<std::uint8_t>(operation);
        frame.data[1] = first;
        frame.data[2] = second;
        frame.data[3] = third;
        put(frame, 4, 4, value);
        const std::size_t before = host_.count(Msg::kFwStatus, address_);
        host_.port.send(frame, false);
        for (int ms = 0; ms < 200; ++ms) {
            advance_();
            if (host_.count(Msg::kFwStatus, address_) > before) return host_.last(Msg::kFwStatus, address_)->data[1];
        }
        return -1;
    }

    // BEGIN to VERIFY, repeating what gets lost. The first answer that is not "ok" ends it. A lost answer to a
    // control operation shows as "wrong state" on the next one: the caller then starts again.
    int send(const std::vector<std::uint8_t>& image, const SimImage& spec, std::uint32_t segment_bytes = kSegmentMax) {
        const auto total = static_cast<std::uint32_t>(image.size());
        int result = control(FwOperation::kBegin, static_cast<std::uint8_t>(spec.family), spec.major, spec.minor, total);
        std::uint8_t segment = 0;
        for (std::uint32_t done = 0; result == 0 && done < total; ++segment) {
            const std::uint32_t length = total - done < segment_bytes ? total - done : segment_bytes;
            result = control(FwOperation::kSegment, segment, 0, 0, length);
            if (result == 0) result = blocks(image.data() + done, length);
            if (result == 0) result = control(FwOperation::kSegmentEnd, segment, 0, 0, crc32c(image.data() + done, length));
            done += length;
        }
        if (result == 0) result = control(FwOperation::kVerify, 0, 0, 0, crc32c(image.data(), image.size()));
        return result;
    }

private:
    int blocks(const std::uint8_t* data, std::uint32_t length) {
        const std::uint32_t frames = (length + kFrameBytes - 1) / kFrameBytes;
        for (std::uint32_t first = 0; first < frames; first += kBlockFrames) {
            const std::uint32_t count = frames - first < kBlockFrames ? frames - first : kBlockFrames;
            const std::uint32_t whole = count == kBlockFrames ? 0xFFFFFFFFU : (1U << count) - 1;
            std::uint32_t have = 0;
            for (int attempt = 0; have != whole; ++attempt) {
                if (attempt == 10) return -1;
                const std::size_t before = host_.count(Msg::kFwStatus, address_);
                for (std::uint32_t i = 0; i < count; ++i) {
                    if ((have >> i) & 1U && i != count - 1) continue;  // the last one is always repeated: it asks
                    CanFrame frame = make_frame(Msg::kFwData, address_);
                    put(frame, 0, 2, first + i);
                    for (std::uint32_t b = 0; b < kFrameBytes; ++b) {
                        const std::uint32_t at = (first + i) * kFrameBytes + b;
                        frame.data[2 + b] = at < length ? data[at] : 0xFF;
                    }
                    host_.port.send(frame, false);
                    advance_();
                }
                for (int ms = 0; ms < 200 && host_.count(Msg::kFwStatus, address_) == before; ++ms) advance_();
                if (host_.count(Msg::kFwStatus, address_) == before) continue;
                const CanFrame& status = *host_.last(Msg::kFwStatus, address_);
                if (status.data[1] != 0) return status.data[1];
                if (get(status, 2, 2) == first) have = static_cast<std::uint32_t>(get(status, 4, 4));
            }
        }
        return 0;
    }

    SimHost& host_;
    std::uint8_t address_;
    std::function<void()> advance_;
};

}  // namespace synwave::firmware
