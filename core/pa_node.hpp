// SYNWAVE-FIRMWARE - the node of an amplifier module or of a driver.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Its sensors are inputs set by whoever runs it (today a simulator). It measures, biases inside its limits,
// asks for less power and tells; it is not the protection, which the circuit does.

#pragma once

#include <cstdint>

#include "can_node.hpp"
#include "node_states.hpp"
#include "protection_state.hpp"

namespace synwave::firmware {

constexpr std::int32_t kTrimStepMv = 50;   // most of one GATE_TRIM
constexpr std::int32_t kTrimTotalMv = 200;  // most the sum of them may reach

// In the units of the frames: 10 mV, 10 mA, 0.1 W, 10 mW, 0.1 degC, 1 mV.
struct PaSensors {
    Reading drain_voltage, current_a, current_b;
    Reading forward, reflected, drive;
    Reading flange, board, heatsink;
    Reading gate_a, gate_b;
    bool loop_closed = false;
    bool hardware_trip = false;
};

// No figure is fixed here: a module without its limits never biases.
struct PaLimits {
    bool valid = false;
    std::int32_t drain_max = 0;
    std::int32_t current_max = 0;  // each half
    std::int32_t temperature_warn = 0;
    std::int32_t temperature_trip = 0;
    std::int32_t reflected_trip = 0;
    std::int32_t power_max = 0;
    std::int32_t drive_threshold = 0;
};

class PaNode : public CanNode {
public:
    PaNode(CanPort& port, NodeType type, std::uint8_t version_major, const std::string& chip_serial)
        : CanNode(port, type == NodeType::kDriver ? Board::kDriver : Board::kPa, type, version_major, chip_serial),
          driver_(type == NodeType::kDriver), over_temperature_(kHostTimeoutMs) {}

    PaSensors sensors;

    void set_limits(const PaLimits& limits) {
        limits_ = limits;
        power_limit_ = limits.power_max;
    }

    NodeState state() const { return machine_.state(); }
    bool gates_biased() const { return machine_.powered(); }
    std::int32_t power_limit() const { return power_limit_; }
    std::uint16_t allowed_permille() const { return allowed_; }
    std::int32_t gate_trim(unsigned half) const { return trim_[half & 1]; }  // mV

protected:
    void on_inhibit(std::uint32_t) override { machine_.safe_off(); }
    void on_host_lost(std::uint32_t) override { machine_.safe_off(); }

    OrderReply on_order(Order order, std::uint16_t parameter, std::uint32_t value, std::uint32_t now) override {
        switch (order) {
            case Order::kSetState: {
                const Result result = machine_.set_state(value, conditions());
                return {result, state_number(), 0};
            }
            case Order::kSetLimit:
                if (!limits_.valid || value > static_cast<std::uint32_t>(power_limit_)) {
                    return {Result::kOutOfLimits, static_cast<std::uint32_t>(power_limit_), 0};
                }
                power_limit_ = static_cast<std::int32_t>(value);
                return {Result::kAccepted, value, 0};
            case Order::kGateTrim:
                return trim(parameter, value, now);
            case Order::kClearFault: {
                const Result result = machine_.clear_fault(cause_present() || !over_temperature_.clear());
                if (result == Result::kAccepted) {
                    for (const Alarm code : kLatching) drop(code);
                }
                return {result, state_number(), 0};
            }
            default:
                return {Result::kUnknownOrder, 0, 0};
        }
    }

    void run(std::uint32_t now) override {
        machine_.boot_done(true);
        machine_.watch_service(in_service(), now);
        const bool hot = limits_.valid && sensors.flange.valid && sensors.flange.raw >= limits_.temperature_trip;
        over_temperature_.update(hot, sensors.flange.valid ? 0 : kHostTimeoutMs + 1);
        if (!bias_permitted()) machine_.bias_withdrawn();
        if (sensors.hardware_trip) trip(Alarm::kHardwareTrip, 0, kAlarmHardwareCut);
        if (!sensors.loop_closed && machine_.loop_opened()) {
            raise(Alarm::kHardwareTrip, Severity::kCritical, 0, kAlarmLatched | kAlarmHardwareCut);
        }
        if (!limits_.valid) return;
        check(sensors.drain_voltage, limits_.drain_max, Alarm::kOvervoltage);
        check(sensors.current_a, limits_.current_max, Alarm::kOvercurrent);
        if (!driver_) check(sensors.current_b, limits_.current_max, Alarm::kOvercurrent);
        check(sensors.reflected, limits_.reflected_trip, Alarm::kReflectedPower);
        check(sensors.flange, limits_.temperature_trip - 1, Alarm::kOvertemperature);
        if (machine_.powered() && !sensors_usable()) trip(Alarm::kSensorInvalid, 0, 0);
        machine_.drive(sensors.drive.valid && sensors.drive.raw >= limits_.drive_threshold, now);
        derate();
    }

    void start_reporting(std::uint32_t first) override {
        fast_.next = first;
        slow_.next = first;
        if (!limits_.valid) raise(Alarm::kConfigInvalid, Severity::kError, 0, 0);
    }

    void report(std::uint32_t now) override {
        const std::uint8_t node = address();
        if (fast_.due(now, 100)) {
            const Reading dc[3] = {sensors.drain_voltage, sensors.current_a, driver_ ? Reading{} : sensors.current_b};
            const Reading rf[3] = {sensors.forward, sensors.reflected, sensors.drive};
            ++sample_;
            transmit(measurement(Msg::kMeasDc, node, dc, sample_));
            transmit(measurement(Msg::kMeasRf, node, rf, sample_));
        }
        if (slow_.due(now, 1000)) {
            const Reading thermal[3] = {sensors.flange, sensors.board, sensors.heatsink};
            const Reading gate[3] = {sensors.gate_a, driver_ ? Reading{} : sensors.gate_b, Reading{}};
            transmit(measurement(Msg::kMeasThermal, node, thermal, sample_));
            transmit(measurement(Msg::kMeasGate, node, gate, sample_));
        }
    }

    std::uint8_t state_number() const override { return static_cast<std::uint8_t>(machine_.state()); }
    std::uint8_t state_flags() const override {
        return static_cast<std::uint8_t>((sensors.hardware_trip || !sensors.loop_closed ? 1U : 0U) | (limits_.valid ? 6U : 0U));
    }

    bool outputs_off() const override { return !machine_.powered(); }
    void on_update(std::uint32_t) override { machine_.safe_off(); }
    void log_measures(std::uint16_t (&out)[kLogMeasures]) const override {
        const Reading values[kLogMeasures] = {sensors.drain_voltage, sensors.current_a, sensors.current_b,
                                              sensors.forward, sensors.reflected, sensors.flange};
        for (unsigned i = 0; i < kLogMeasures; ++i) out[i] = logged(values[i]);
    }

private:
    static constexpr Alarm kLatching[] = {Alarm::kHardwareTrip, Alarm::kOvervoltage, Alarm::kOvercurrent,
                                          Alarm::kReflectedPower, Alarm::kOvertemperature, Alarm::kSensorInvalid};

    bool in_service() const { return (host_flags() & kHostService) != 0 && !bias_permitted(); }

    // parameter: 0 half A, 1 half B; value: millivolts, signed. The answer is the trim as it stands.
    OrderReply trim(std::uint16_t half, std::uint32_t value, std::uint32_t now) {
        const auto step = static_cast<std::int32_t>(value);
        const Result result = machine_.enter_service(in_service() && limits_.valid, now);
        if (result != Result::kAccepted) return {result, 0, 0};
        if (half > 1 || step < -kTrimStepMv || step > kTrimStepMv || trim_[half] + step < -kTrimTotalMv || trim_[half] + step > kTrimTotalMv) {
            return {Result::kOutOfLimits, half > 1 ? 0U : static_cast<std::uint32_t>(trim_[half]), 0};
        }
        trim_[half] += step;
        return {Result::kAccepted, static_cast<std::uint32_t>(trim_[half]), 0};
    }

    // The readings a limit needs. Without one of them the module cannot stay biased.
    bool sensors_usable() const {
        return sensors.drain_voltage.valid && sensors.current_a.valid && (driver_ || sensors.current_b.valid) &&
               sensors.reflected.valid && sensors.flange.valid;
    }

    Conditions conditions() const {
        return {limits_.valid, limits_.valid && sensors_usable() && !cause_present(), sensors.loop_closed, bias_permitted(), host_fresh()};
    }

    bool cause_present() const {
        if (sensors.hardware_trip) return true;
        if (!limits_.valid) return false;
        const auto over = [](const Reading& value, std::int32_t limit) { return value.valid && value.raw > limit; };
        return over(sensors.drain_voltage, limits_.drain_max) || over(sensors.current_a, limits_.current_max) ||
               over(sensors.current_b, limits_.current_max) || over(sensors.reflected, limits_.reflected_trip) ||
               over(sensors.flange, limits_.temperature_trip - 1) || !sensors.flange.valid;
    }

    void trip(Alarm code, std::int32_t value, std::uint8_t flags) {
        machine_.trip();
        raise(code, Severity::kCritical, static_cast<std::uint16_t>(value), static_cast<std::uint8_t>(flags | kAlarmLatched));
    }

    void check(const Reading& value, std::int32_t limit, Alarm code) {
        if (value.valid && value.raw > limit) trip(code, value.raw, 0);
    }

    // From all the power at the warning temperature down to half of it 5 degrees below the trip.
    void derate() {
        const std::int32_t low = limits_.temperature_warn;
        const std::int32_t high = limits_.temperature_trip - 50;
        const bool wanted = sensors.flange.valid && sensors.flange.raw >= low;
        std::int32_t allowed = 1000;
        if (wanted) allowed = sensors.flange.raw >= high || high <= low ? 500 : 1000 - 500 * (sensors.flange.raw - low) / (high - low);
        allowed_ = static_cast<std::uint16_t>(allowed);
        machine_.derate(wanted);
        if (machine_.state() == NodeState::kDerated) {
            raise(Alarm::kDerateRequest, Severity::kWarning, allowed_, 0);
        } else if (!wanted) {
            drop(Alarm::kDerateRequest);
        }
    }

    bool driver_;
    Protection over_temperature_;
    NodeMachine machine_;
    PaLimits limits_;
    Every fast_;
    Every slow_;
    std::int32_t power_limit_ = 0;
    std::int32_t trim_[2] = {};
    std::uint16_t allowed_ = 1000;
    std::uint8_t sample_ = 0;
};

}  // namespace synwave::firmware
