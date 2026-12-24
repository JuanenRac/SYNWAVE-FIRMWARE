// SYNWAVE-FIRMWARE - the node of the fan board: six fans.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// In doubt, everything at full speed: with no host, no order, no address or a failed fan the fans do not slow
// down, and an INHIBIT never stops them.

#pragma once

#include <cstdint>

#include "can_node.hpp"
#include "node_states.hpp"

namespace synwave::firmware {

constexpr unsigned kFans = 6;
constexpr std::uint32_t kFanStaggerMs = 500;
constexpr std::uint32_t kFanStartMs = 5000;
constexpr std::uint32_t kFanOrderTimeoutMs = 3000;
constexpr std::uint32_t kFanDetectMs = 3000;
constexpr std::uint32_t kFanRecoverMs = 10000;
constexpr std::uint32_t kFanManualMs = 30 * 60 * 1000;

enum class FanMode { kStart, kRun, kFull, kService };

// Measured at the factory at 20, 40, 60, 80 and 100 %; the current is that of a healthy fan at full speed.
struct FanCurve {
    std::int32_t rpm[5] = {};
    std::int32_t current_full = 0;    // 10 mA
    std::int32_t supply_min = 0;      // 10 mV
    std::int32_t supply_max = 0;      // 10 mV

    std::int32_t expected_rpm(std::uint8_t percent) const {
        if (percent <= 20) return rpm[0] * percent / 20;
        const unsigned at = percent >= 100 ? 3 : (percent - 20U) / 20U;
        const std::int32_t past = static_cast<std::int32_t>(percent) - static_cast<std::int32_t>(20 + 20 * at);
        return rpm[at] + (rpm[at + 1] - rpm[at]) * past / 20;
    }
};

struct FanSensors {
    Reading speed[kFans];    // rpm
    Reading current[kFans];  // 10 mA
    Reading supply_voltage, supply_current;
    Reading inlet, board, outlet;  // 0.1 degC
};

class FanNode : public CanNode {
public:
    FanNode(CanPort& port, std::uint8_t version_major, const std::string& chip_serial)
        : CanNode(port, Board::kFan, NodeType::kFanBoard, version_major, chip_serial) {}

    FanSensors sensors;
    FanCurve curve;

    std::uint8_t duty(unsigned fan) const { return duty_[fan]; }
    FanMode mode() const { return mode_; }
    std::uint8_t flags_of(unsigned fan) const { return flags_[fan]; }

protected:
    void on_inhibit(std::uint32_t) override {}  // the order is for the RF: the fans keep running
    void on_conflict(std::uint32_t) override { lose_orders(); }
    void on_host_lost(std::uint32_t) override { lose_orders(); }

    OrderReply on_order(Order order, std::uint16_t parameter, std::uint32_t value, std::uint32_t now) override {
        if (order == Order::kClearFault) {  // a fan clears itself by turning well, never by an order
            bool failed = false;
            for (const std::uint8_t flags : flags_) failed = failed || flags != 0;
            return {failed ? Result::kFaultPresent : Result::kAccepted, 0, 0};
        }
        if (order != Order::kFanSet) return {Result::kUnknownOrder, 0, 0};
        const std::uint32_t percent = value & 0xFF;
        const std::uint32_t manual = (value >> 8) & 0xFF;
        if (parameter == 0 || parameter >= (1U << kFans) || percent < 1 || percent > 100 || manual > 1 || (value >> 16) != 0) {
            return {Result::kOutOfLimits, 0, 0};
        }
        if (!host_fresh()) return {Result::kWrongState, 0, 0};
        for (unsigned fan = 0; fan < kFans; ++fan) {
            if ((parameter >> fan) & 1U) asked_[fan] = static_cast<std::uint8_t>(percent);
        }
        ordered_ = true;
        ordered_at_ = now;
        if (manual == 1) {
            if (!manual_) manual_at_ = now;
            manual_ = true;
        } else {
            manual_ = false;
        }
        return {Result::kAccepted, value, 0};
    }

    void run(std::uint32_t now) override {
        if (!running_) {
            running_ = true;
            began_ = now;
        }
        if (ordered_ && now - ordered_at_ >= kFanOrderTimeoutMs) ordered_ = false;
        if (manual_ && now - manual_at_ >= kFanManualMs) manual_ = false;
        const bool starting = now - began_ < kFanStartMs;
        if (starting) {
            mode_ = FanMode::kStart;
        } else if (!host_fresh() || !ordered_ || updating() || address_state() != AddressState::kOwned) {
            mode_ = FanMode::kFull;
        } else {
            mode_ = manual_ ? FanMode::kService : FanMode::kRun;
        }
        bool failed = false;
        for (unsigned fan = 0; fan < kFans; ++fan) failed = failed || (flags_[fan] & 3U) != 0;
        for (unsigned fan = 0; fan < kFans; ++fan) {
            std::uint8_t duty = 100;
            if (starting) {
                duty = now - began_ >= fan * kFanStaggerMs ? 100 : 0;
            } else if ((mode_ == FanMode::kRun || mode_ == FanMode::kService) && !failed) {
                duty = asked_[fan];
            }
            if (duty != duty_[fan]) {
                duty_[fan] = duty;
                steady_at_[fan] = now;
            }
            watch(fan, now);
        }
        summarize();
    }

    void start_reporting(std::uint32_t first) override { slow_.next = first; }

    void report(std::uint32_t now) override {
        if (!slow_.due(now, 1000)) return;
        const std::uint8_t node = address();
        ++sample_;
        for (unsigned fan = 0; fan < kFans; ++fan) {
            CanFrame frame = make_frame(Msg::kMeasFan, node);
            frame.data[0] = static_cast<std::uint8_t>(fan + 1);
            frame.data[1] = duty_[fan];
            std::uint8_t quality = 1;
            if (sensors.speed[fan].valid) {
                quality |= 2;
                put(frame, 2, 2, static_cast<std::uint16_t>(sensors.speed[fan].raw));
            }
            if (sensors.current[fan].valid) {
                quality |= 4;
                put(frame, 4, 2, static_cast<std::uint16_t>(sensors.current[fan].raw));
            }
            frame.data[6] = quality;
            frame.data[7] = static_cast<std::uint8_t>(flags_[fan] | (mode_ == FanMode::kFull ? 8U : 0U));
            transmit(frame);
        }
        const Reading supply[3] = {sensors.supply_voltage, sensors.supply_current, Reading{}};
        const Reading air[3] = {sensors.inlet, sensors.board, sensors.outlet};
        transmit(measurement(Msg::kMeasFanSupply, node, supply, sample_));
        transmit(measurement(Msg::kMeasThermal, node, air, sample_));
    }

    // On the bus the board reads SAFE_OFF while it holds every fan at full speed.
    std::uint8_t state_number() const override {
        const NodeState state = mode_ == FanMode::kStart     ? NodeState::kBoot
                                : mode_ == FanMode::kFull    ? NodeState::kSafeOff
                                : mode_ == FanMode::kService ? NodeState::kService
                                                             : NodeState::kReady;
        return static_cast<std::uint8_t>(state);
    }
    std::uint8_t state_flags() const override { return 6; }

    bool outputs_off() const override { return true; }  // fans feed no RF; they run at full during an update
    void on_update(std::uint32_t) override { lose_orders(); }
    void log_measures(std::uint16_t (&out)[kLogMeasures]) const override {
        const Reading values[5] = {sensors.supply_voltage, sensors.supply_current, sensors.inlet, sensors.board, sensors.outlet};
        for (unsigned i = 0; i < 5; ++i) out[i] = logged(values[i]);
        out[5] = kLogNotMeasured;
    }

private:
    void lose_orders() {
        ordered_ = false;
        manual_ = false;
    }

    // Stopped or slow after 3 s at a steady speed; it clears after turning well for 10 s.
    void watch(unsigned fan, std::uint32_t now) {
        const Reading& speed = sensors.speed[fan];
        std::uint8_t seen = 0;
        if (duty_[fan] > 0) {
            if (!speed.valid || speed.raw == 0) {
                seen = 1;
            } else if (speed.raw * 10 < curve.expected_rpm(duty_[fan]) * 7) {
                seen = 2;
            }
        }
        if (seen == 0) {
            bad_[fan] = false;
            if (flags_[fan] == 0 || duty_[fan] == 0) return;
            if (!good_[fan]) good_at_[fan] = now;
            good_[fan] = true;
            if (now - good_at_[fan] >= kFanRecoverMs) flags_[fan] = 0;
        } else {
            good_[fan] = false;
            if (!bad_[fan]) bad_at_[fan] = now;
            bad_[fan] = true;
            if (now - bad_at_[fan] >= kFanDetectMs && now - steady_at_[fan] >= kFanDetectMs) flags_[fan] = seen;
        }
    }

    void summarize() {
        std::uint16_t stopped = 0;
        std::uint16_t slow = 0;
        std::uint16_t heavy = 0;
        for (unsigned fan = 0; fan < kFans; ++fan) {
            if (flags_[fan] == 1) stopped = static_cast<std::uint16_t>(fan + 1);
            if (flags_[fan] == 2) slow = static_cast<std::uint16_t>(fan + 1);
            const Reading& current = sensors.current[fan];
            if (curve.current_full > 0 && current.valid && current.raw * 10 > curve.current_full * 13) {
                heavy = static_cast<std::uint16_t>(fan + 1);
            }
        }
        tell(Alarm::kFanStopped, stopped != 0, stopped);
        tell(Alarm::kFanSlow, slow != 0, slow);
        tell(Alarm::kFanOvercurrent, heavy != 0, heavy);
        const Reading& supply = sensors.supply_voltage;
        const bool outside = curve.supply_max > 0 && supply.valid && (supply.raw < curve.supply_min || supply.raw > curve.supply_max);
        tell(Alarm::kFanSupplyOutOfRange, outside, static_cast<std::uint16_t>(supply.raw));  // 0 V is outside too
    }

    // value: the number of the fan, or the supply voltage in 10 mV.
    void tell(Alarm code, bool present, std::uint16_t value) {
        if (present) {
            raise(code, Severity::kWarning, value, 0);
        } else {
            drop(code);
        }
    }

    Every slow_;
    FanMode mode_ = FanMode::kStart;
    std::uint8_t duty_[kFans] = {};
    std::uint8_t asked_[kFans] = {100, 100, 100, 100, 100, 100};
    std::uint8_t flags_[kFans] = {};
    bool bad_[kFans] = {};
    bool good_[kFans] = {};
    std::uint32_t bad_at_[kFans] = {};
    std::uint32_t good_at_[kFans] = {};
    std::uint32_t steady_at_[kFans] = {};
    std::uint32_t began_ = 0;
    std::uint32_t ordered_at_ = 0;
    std::uint32_t manual_at_ = 0;
    std::uint8_t sample_ = 0;
    bool running_ = false;
    bool ordered_ = false;
    bool manual_ = false;
};

}  // namespace synwave::firmware
