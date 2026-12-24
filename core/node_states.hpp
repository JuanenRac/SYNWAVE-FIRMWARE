// SYNWAVE-FIRMWARE - the states of a module controller.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Nothing goes up from SAFE_OFF on its own: only an order of the host does. A cut of the circuit latches a
// fault from any state. The hardware protection does not depend on this code.

#pragma once

#include <cstdint>

#include "can_protocol.hpp"

namespace synwave::firmware {

enum class NodeState : std::uint8_t {
    kBoot = 0,
    kSafeOff = 1,
    kReady = 2,
    kBiased = 3,
    kActive = 4,
    kDerated = 5,
    kFaultLatched = 6,
    kService = 7,  // gates off; reached by an authorised order while the equipment is in service
    kUpdate = 8,   // told in the heartbeat while the loader takes an image
};

constexpr std::uint32_t kDriveOffMs = 1000;
constexpr std::uint32_t kServiceIdleMs = 10 * 60 * 1000;

// What the node knows when an order arrives. Everything unknown is false.
struct Conditions {
    bool limits_valid = false;
    bool rails_ok = false;
    bool loop_closed = false;
    bool bias_permitted = false;
    bool host_fresh = false;
};

class NodeMachine {
public:
    void boot_done(bool self_test_passed) {
        if (state_ == NodeState::kBoot) state_ = self_test_passed ? NodeState::kSafeOff : NodeState::kFaultLatched;
    }

    // The order SET_STATE: only SAFE_OFF, READY and BIASED can be asked for.
    Result set_state(std::uint32_t target, const Conditions& now) {
        if (state_ == NodeState::kBoot) return Result::kWrongState;
        if (target == static_cast<std::uint32_t>(NodeState::kSafeOff)) {
            if (state_ == NodeState::kFaultLatched) return Result::kWrongState;
            state_ = NodeState::kSafeOff;
            return Result::kAccepted;
        }
        if (target != static_cast<std::uint32_t>(NodeState::kReady) && target != static_cast<std::uint32_t>(NodeState::kBiased)) {
            return Result::kOutOfLimits;
        }
        if (state_ == NodeState::kFaultLatched) return Result::kFaultPresent;
        if (state_ == NodeState::kService) return Result::kWrongState;  // through SAFE_OFF
        if (target == static_cast<std::uint32_t>(NodeState::kReady)) {
            if (!now.limits_valid || !now.rails_ok || !now.host_fresh) return Result::kWrongState;
            state_ = NodeState::kReady;
            return Result::kAccepted;
        }
        if (powered()) return Result::kAccepted;
        if (state_ != NodeState::kReady) return Result::kWrongState;
        if (!now.loop_closed) return Result::kHardwareCut;
        if (!now.limits_valid || !now.rails_ok || !now.bias_permitted || !now.host_fresh) return Result::kWrongState;
        state_ = NodeState::kBiased;
        drive_seen_ = false;
        return Result::kAccepted;
    }

    // INHIBIT and a lost host heartbeat: off, unless a fault is already latched.
    void safe_off() {
        if (state_ != NodeState::kBoot && state_ != NodeState::kFaultLatched) state_ = NodeState::kSafeOff;
    }

    // An authorised order of the service: only from off, and it never biases.
    Result enter_service(bool equipment_in_service, std::uint32_t now_ms) {
        if (state_ == NodeState::kFaultLatched) return Result::kFaultPresent;
        if (!equipment_in_service || (state_ != NodeState::kSafeOff && state_ != NodeState::kService)) return Result::kWrongState;
        state_ = NodeState::kService;
        service_at_ = now_ms;
        return Result::kAccepted;
    }

    // Ten minutes without an order, or the equipment out of service, ends it.
    void watch_service(bool equipment_in_service, std::uint32_t now_ms) {
        if (state_ == NodeState::kService && (!equipment_in_service || now_ms - service_at_ >= kServiceIdleMs)) state_ = NodeState::kSafeOff;
    }

    // The host no longer permits bias.
    void bias_withdrawn() {
        if (powered()) state_ = NodeState::kReady;
    }

    // An open loop only cuts, and is only a fault, while the gates are biased.
    bool loop_opened() {
        if (!powered()) return false;
        state_ = NodeState::kFaultLatched;
        return true;
    }

    void trip() { state_ = NodeState::kFaultLatched; }

    Result clear_fault(bool cause_present) {
        if (state_ != NodeState::kFaultLatched) return Result::kWrongState;
        if (cause_present) return Result::kFaultPresent;
        state_ = NodeState::kSafeOff;
        return Result::kAccepted;
    }

    // The node decides ACTIVE by measuring the drive, never by an order.
    void drive(bool above_threshold, std::uint32_t now_ms) {
        if (above_threshold) {
            drive_seen_ = true;
            drive_at_ = now_ms;
            if (state_ == NodeState::kBiased) state_ = NodeState::kActive;
        } else if ((state_ == NodeState::kActive || state_ == NodeState::kDerated) && drive_seen_ && now_ms - drive_at_ >= kDriveOffMs) {
            state_ = NodeState::kBiased;
        }
    }

    void derate(bool wanted) {
        if (wanted && state_ == NodeState::kActive) state_ = NodeState::kDerated;
        if (!wanted && state_ == NodeState::kDerated) state_ = NodeState::kActive;
    }

    NodeState state() const { return state_; }
    bool powered() const { return state_ == NodeState::kBiased || state_ == NodeState::kActive || state_ == NodeState::kDerated; }

private:
    NodeState state_ = NodeState::kBoot;
    bool drive_seen_ = false;
    std::uint32_t drive_at_ = 0;
    std::uint32_t service_at_ = 0;
};

}  // namespace synwave::firmware
