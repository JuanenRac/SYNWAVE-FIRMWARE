// SYNWAVE-FIRMWARE - the node of a power supply of the amplifiers.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Two outputs: the main one, adjustable, and the auxiliary one of the fans and drivers. The auxiliary comes on
// first and goes off last. Without the host the main output never rises: it goes down and off.

#pragma once

#include <cstdint>

#include "can_node.hpp"
#include "node_states.hpp"

namespace synwave::firmware {

// In 10 mV and 10 mA. ceiling is the maximum the circuit of this supply reports; 0 means unknown.
struct PsuLimits {
    std::int32_t voltage_min = 0;
    std::int32_t ceiling = 0;
    std::int32_t current_max = 0;
    std::int32_t temperature_trip = 0;  // 0.1 degC
};

struct PsuSensors {
    Reading output_current, temperature, board, aux_voltage, aux_current, driver_current;
    bool input_ok = false;
    bool output_fault = false;
    bool aux_fault = false;
};

constexpr std::uint32_t kPsuUpPerSecond = 100;     // 1 V/s
constexpr std::uint32_t kPsuDownPerSecond = 1000;  // 10 V/s

class PsuNode : public CanNode {
public:
    PsuNode(CanPort& port, std::uint8_t version_major, const std::string& chip_serial)
        : CanNode(port, Board::kPowerSupply, NodeType::kPowerSupply, version_major, chip_serial) {}

    PsuSensors sensors;
    PsuLimits limits;

    NodeState state() const { return machine_.state(); }
    bool main_on() const { return main_on_; }
    bool aux_on() const { return aux_on_; }
    std::int32_t applied_voltage() const { return applied_ / 1000; }

protected:
    void on_inhibit(std::uint32_t) override { shut_main(); }
    void on_host_lost(std::uint32_t) override {
        shut_main();
        machine_.safe_off();
    }

    OrderReply on_order(Order order, std::uint16_t parameter, std::uint32_t value, std::uint32_t) override {
        switch (order) {
            case Order::kSetState: {
                if (value == static_cast<std::uint32_t>(NodeState::kBiased)) return {Result::kOutOfLimits, state_number(), 0};
                const Conditions now{limits_known(), sensors.input_ok, true, false, host_fresh()};
                const Result result = machine_.set_state(value, now);
                if (result == Result::kAccepted && machine_.state() == NodeState::kSafeOff) shut_main();
                return {result, state_number(), 0};
            }
            case Order::kPsuSetVoltage:
                if (!limits_known() || value < static_cast<std::uint32_t>(limits.voltage_min) ||
                    value > static_cast<std::uint32_t>(limits.ceiling)) {
                    return {Result::kOutOfLimits, static_cast<std::uint32_t>(wanted_), 0};
                }
                if (!host_fresh()) return {Result::kWrongState, static_cast<std::uint32_t>(wanted_), 0};
                wanted_ = static_cast<std::int32_t>(value);
                return {Result::kAccepted, value, 0};
            case Order::kPsuSetCurrentLimit:
                if (value > static_cast<std::uint32_t>(limits.current_max)) {
                    return {Result::kOutOfLimits, static_cast<std::uint32_t>(current_limit_), 0};
                }
                current_limit_ = static_cast<std::int32_t>(value);
                return {Result::kAccepted, value, 0};
            case Order::kPsuOutput:
                return output(parameter, value);
            case Order::kClearFault: {
                const Result result = machine_.clear_fault(fault_present());
                if (result == Result::kAccepted) {
                    drop(Alarm::kPsuOutputFault);
                    drop(Alarm::kPsuOvertemperature);
                    drop(Alarm::kPsuInputLost);
                }
                return {result, state_number(), 0};
            }
            default:
                return {Result::kUnknownOrder, 0, 0};
        }
    }

    void run(std::uint32_t now) override {
        machine_.boot_done(true);
        const std::uint32_t passed = now - ran_at_;
        ran_at_ = now;
        if (sensors.output_fault || sensors.aux_fault) fault(Alarm::kPsuOutputFault);
        if (limits.temperature_trip > 0 && sensors.temperature.valid && sensors.temperature.raw >= limits.temperature_trip) {
            fault(Alarm::kPsuOvertemperature);
        }
        if (main_on_ && !sensors.input_ok) fault(Alarm::kPsuInputLost);
        ramp(passed);
    }

    void start_reporting(std::uint32_t first) override {
        fast_.next = first;
        slow_.next = first;
    }

    void report(std::uint32_t now) override {
        const std::uint8_t node = address();
        if (fast_.due(now, 100)) {
            // The voltage a real supply would measure; here it follows the ramp of the simulation.
            const Reading out = {applied_voltage(), true};
            const Reading values[3] = {out, sensors.output_current, out};
            transmit(measurement(Msg::kMeasPsu, node, values, ++sample_));
        }
        if (slow_.due(now, 1000)) {
            const Reading thermal[3] = {sensors.temperature, sensors.board, Reading{}};
            const Reading aux[3] = {sensors.aux_voltage, sensors.aux_current, sensors.driver_current};
            transmit(measurement(Msg::kMeasThermal, node, thermal, sample_));
            transmit(measurement(Msg::kMeasPsuAux, node, aux, sample_));
        }
    }

    std::uint8_t state_number() const override { return static_cast<std::uint8_t>(machine_.state()); }
    std::uint8_t state_flags() const override { return limits_known() ? 6 : 0; }

    bool outputs_off() const override { return !main_on_ && applied_ == 0 && !aux_on_; }
    void on_update(std::uint32_t) override {
        shut_main();
        machine_.safe_off();
    }
    void log_measures(std::uint16_t (&out)[kLogMeasures]) const override {
        const Reading values[kLogMeasures] = {Reading{applied_voltage(), true}, sensors.output_current, sensors.temperature,
                                              sensors.aux_voltage, sensors.aux_current, sensors.driver_current};
        for (unsigned i = 0; i < kLogMeasures; ++i) out[i] = logged(values[i]);
    }

private:
    bool limits_known() const { return limits.ceiling > 0 && limits.voltage_min > 0 && limits.voltage_min <= limits.ceiling; }

    bool fault_present() const {
        return sensors.output_fault || sensors.aux_fault || !sensors.input_ok ||
               (limits.temperature_trip > 0 && sensors.temperature.valid && sensors.temperature.raw >= limits.temperature_trip);
    }

    OrderReply output(std::uint16_t which, std::uint32_t on) {
        if (which > 1 || on > 1) return {Result::kOutOfLimits, 0, 0};
        if (which == 1) {
            if (on == 0 && (main_on_ || applied_ > 0)) return {Result::kWrongState, 1, 0};  // the main output goes first
            if (on == 1 && (!sensors.input_ok || sensors.aux_fault)) return {Result::kFaultPresent, 0, 0};
            aux_on_ = on == 1;
            return {Result::kAccepted, on, 0};
        }
        if (on == 0) {
            shut_main();
            return {Result::kAccepted, 0, 0};
        }
        if (!limits_known()) {
            raise(Alarm::kPsuCeilingMismatch, Severity::kError, 0, 0);
            return {Result::kOutOfLimits, 0, 0};
        }
        if (machine_.state() == NodeState::kFaultLatched) return {Result::kFaultPresent, 0, 0};
        if (machine_.state() != NodeState::kReady || !aux_on_ || !host_fresh()) return {Result::kWrongState, 0, 0};
        if (wanted_ < limits.voltage_min) wanted_ = limits.voltage_min;
        if (!main_on_) applied_ = limits.voltage_min * 1000;
        main_on_ = true;
        return {Result::kAccepted, 1, 0};
    }

    void shut_main() { main_on_ = false; }  // the ramp takes it down

    void fault(Alarm code) {
        machine_.trip();
        main_on_ = false;
        applied_ = 0;
        if (sensors.aux_fault) aux_on_ = false;
        raise(code, Severity::kError, 0, kAlarmLatched);
    }

    // applied_ is kept in 10 uV so that a step of one millisecond is not lost.
    void ramp(std::uint32_t passed_ms) {
        const std::int32_t target = main_on_ ? wanted_ * 1000 : 0;
        const std::int32_t step = static_cast<std::int32_t>(passed_ms > 100 ? 100 : passed_ms);
        if (applied_ < target) {
            applied_ += step * static_cast<std::int32_t>(kPsuUpPerSecond);
            if (applied_ > target) applied_ = target;
        } else if (applied_ > target) {
            applied_ -= step * static_cast<std::int32_t>(kPsuDownPerSecond);
            if (applied_ < target) applied_ = target;
        }
    }

    NodeMachine machine_;
    Every fast_;
    Every slow_;
    std::int32_t wanted_ = 0;
    std::int32_t applied_ = 0;
    std::int32_t current_limit_ = 0;
    std::uint32_t ran_at_ = 0;
    std::uint8_t sample_ = 0;
    bool main_on_ = false;
    bool aux_on_ = false;
};

}  // namespace synwave::firmware
