// SYNWAVE-FIRMWARE - the receiving side of an update over the bus (FW_CONTROL, FW_DATA, FW_STATUS).
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// The image goes to the zone that is not running. It comes in segments of up to 393216 bytes, each frame with
// its index and 6 bytes; every block of 32 frames is answered with the map of what arrived, and is written
// when it is whole. Nothing is chosen to boot until the CRC, the signature and the rest of the header hold.
// Whether the node may take an update (RF inhibited, outputs off) is decided by the node, not here.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "boot_loader.hpp"

namespace synwave::firmware {

constexpr std::uint32_t kSegmentMax = 393216;
constexpr std::uint32_t kBlockFrames = 32;
constexpr std::uint32_t kFrameBytes = 6;

enum class FwOperation : std::uint8_t { kBegin = 1, kSegment = 2, kSegmentEnd = 3, kVerify = 4, kActivate = 5, kConfirm = 6, kAbort = 7 };
enum class FwState : std::uint8_t { kIdle = 0, kErasing = 1, kReceiving = 2, kChecking = 3, kReady = 4, kTrial = 5, kError = 6 };
enum class FwResult : std::uint8_t {
    kOk = 0, kState = 1, kSize = 2, kCrc = 3, kSignature = 4, kFamily = 5, kOldVersion = 6, kFlash = 7, kRfNotInhibited = 8
};

struct FwStatus {
    FwState state = FwState::kIdle;
    FwResult result = FwResult::kOk;
    std::uint16_t first_index = 0;
    std::uint32_t received = 0;
};

class FwReceiver {
public:
    explicit FwReceiver(BootLoader& loader) : loader_(loader) {}

    bool updating() const { return state_ == FwState::kReceiving || state_ == FwState::kReady; }
    bool activated() const { return activated_; }
    FwState state() const { return loader_.pending() && state_ == FwState::kIdle ? FwState::kTrial : state_; }
    BootLoader& loader() { return loader_; }

    FwStatus control(FwOperation operation, std::uint8_t first, std::uint8_t second, std::uint8_t third, std::uint32_t value) {
        switch (operation) {
            case FwOperation::kBegin:
                return begin(static_cast<Family>(first), second, third, value);
            case FwOperation::kSegment:
                if (state_ != FwState::kReceiving || open_ || first != segment_) return answer(FwResult::kState);
                if (value == 0 || value > kSegmentMax || value > total_ - done_) return fail(FwResult::kSize);
                open_ = true;
                length_ = value;
                block_ = 0;
                map_ = 0;
                crc_ = 0;
                return answer(FwResult::kOk);
            case FwOperation::kSegmentEnd:
                if (state_ != FwState::kReceiving || !open_ || first != segment_ || block_ * kBlockFrames < frames()) {
                    return answer(FwResult::kState);
                }
                if (value != crc_) return fail(FwResult::kCrc);
                done_ += length_;
                open_ = false;
                ++segment_;
                return answer(FwResult::kOk);
            case FwOperation::kVerify:
                return verify(value);
            case FwOperation::kActivate:
                if (state_ != FwState::kReady) return answer(FwResult::kState);
                if (!loader_.activate()) return fail(FwResult::kFlash);
                activated_ = true;
                return answer(FwResult::kOk);
            case FwOperation::kConfirm:
                if (!loader_.pending()) return answer(FwResult::kState);
                return answer(loader_.confirm() ? FwResult::kOk : FwResult::kFlash);
            case FwOperation::kAbort:
                if (activated_ || loader_.pending()) return answer(FwResult::kState);
                state_ = FwState::kIdle;
                return answer(FwResult::kOk);
        }
        return answer(FwResult::kState);
    }

    // true when there is a status to send.
    bool data(std::uint16_t index, const std::uint8_t* bytes, FwStatus& out) {
        if (state_ != FwState::kReceiving || !open_ || index >= frames()) return false;
        const std::uint32_t block = index / kBlockFrames;
        const bool last = index % kBlockFrames == kBlockFrames - 1 || index == frames() - 1;
        if (block < block_) {  // the status of a whole block was lost
            if (!last) return false;
            out = block_status(block, full(block));
            return true;
        }
        if (block > block_) return false;
        std::memcpy(buffer_ + (index % kBlockFrames) * kFrameBytes, bytes, kFrameBytes);
        map_ |= 1U << (index % kBlockFrames);
        if (map_ != full(block)) {
            if (!last) return false;
            out = block_status(block, map_);
            return true;
        }
        const std::uint32_t at = block * kBlockFrames * kFrameBytes;
        const std::uint32_t size = length_ - at < sizeof(buffer_) ? length_ - at : static_cast<std::uint32_t>(sizeof(buffer_));
        if (!loader_.flash().write(loader_.target(), done_ + at, buffer_, size)) {
            out = fail(FwResult::kFlash);
            return true;
        }
        crc_ = crc32c(buffer_, size, crc_);
        total_crc_ = crc32c(buffer_, size, total_crc_);
        ++block_;
        map_ = 0;
        out = block_status(block, full(block));
        return true;
    }

    // The node stops the update: a lost host, the RF permitted again or no frames for too long.
    FwStatus stop(FwResult why) { return fail(why); }

private:
    FwStatus begin(Family family, std::uint8_t major, std::uint8_t minor, std::uint32_t total) {
        if (activated_ || loader_.pending()) return answer(FwResult::kState);  // the other zone is the way back
        ImageHeader running;
        state_ = FwState::kIdle;
        if (total <= kImageHeaderBytes || total > loader_.flash().capacity()) return fail(FwResult::kSize);
        if (loader_.running() >= 0 && loader_.check(loader_.running(), running) == ImageCheck::kOk && running.family != family) {
            return fail(FwResult::kFamily);
        }
        if (!loader_.flash().erase(loader_.target())) return fail(FwResult::kFlash);
        state_ = FwState::kReceiving;
        family_ = family;
        major_ = major;
        minor_ = minor;
        total_ = total;
        done_ = 0;
        total_crc_ = 0;
        segment_ = 0;
        open_ = false;
        return answer(FwResult::kOk);
    }

    FwStatus verify(std::uint32_t crc) {
        if (state_ != FwState::kReceiving || open_ || done_ != total_) return answer(FwResult::kState);
        if (crc != total_crc_) return fail(FwResult::kCrc);
        ImageHeader header;
        switch (loader_.check(loader_.target(), header)) {
            case ImageCheck::kOk:
                break;
            case ImageCheck::kFamily:
                return fail(FwResult::kFamily);
            case ImageCheck::kOld:
                return fail(FwResult::kOldVersion);
            case ImageCheck::kSize:
                return fail(FwResult::kSize);
            case ImageCheck::kRead:
                return fail(FwResult::kFlash);
            default:
                return fail(FwResult::kSignature);
        }
        if (header.family != family_) return fail(FwResult::kFamily);
        if (header.major != major_ || header.minor != minor_) return fail(FwResult::kOldVersion);
        if (header.length + kImageHeaderBytes != total_) return fail(FwResult::kSize);
        state_ = FwState::kReady;
        return answer(FwResult::kOk);
    }

    std::uint32_t frames() const { return (length_ + kFrameBytes - 1) / kFrameBytes; }
    std::uint32_t full(std::uint32_t block) const {
        const std::uint32_t left = frames() - block * kBlockFrames;
        return left >= kBlockFrames ? 0xFFFFFFFFU : (1U << left) - 1;
    }
    FwStatus block_status(std::uint32_t block, std::uint32_t map) const {
        return {state_, FwResult::kOk, static_cast<std::uint16_t>(block * kBlockFrames), map};
    }
    FwStatus answer(FwResult result) const { return {state(), result, 0, 0}; }
    FwStatus fail(FwResult result) {
        state_ = FwState::kError;
        open_ = false;
        return answer(result);
    }

    BootLoader& loader_;
    std::uint8_t buffer_[kBlockFrames * kFrameBytes] = {};
    FwState state_ = FwState::kIdle;
    Family family_ = Family::kPa;
    std::uint8_t major_ = 0, minor_ = 0, segment_ = 0;
    std::uint32_t total_ = 0, done_ = 0, length_ = 0, block_ = 0, map_ = 0, crc_ = 0, total_crc_ = 0;
    bool open_ = false;
    bool activated_ = false;
};

}  // namespace synwave::firmware
