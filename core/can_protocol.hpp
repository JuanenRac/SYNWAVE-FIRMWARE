// SYNWAVE-FIRMWARE - the frames of the bus between the compute module and the module controllers.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// The contract is schemas/catalog/can.json of SYNWAVE-CORE; tests/can_vectors.hpp holds its shared frames.
// CAN 2.0A, 8 data bytes, little-endian, identifier = class << 8 | message << 5 | address. The bus protects
// nothing: no message of it can undo a cut of the hardware.

#pragma once

#include <cstddef>
#include <cstdint>

namespace synwave::firmware {

struct CanFrame {
    std::uint16_t id = 0;
    std::uint8_t length = 8;
    std::uint8_t data[8] = {};
};

// The base identifier of each message; the address of the node is added.
enum class Msg : std::uint16_t {
    kAlarm = 0x000,
    kInhibit = 0x100,
    kCommand = 0x120,
    kCommandAck = 0x140,
    kHostHeartbeat = 0x200,
    kNodeHeartbeat = 0x220,
    kMeasDc = 0x300,
    kMeasRf = 0x320,
    kMeasThermal = 0x340,
    kMeasGate = 0x360,
    kMeasPsu = 0x380,
    kMeasFan = 0x3A0,
    kMeasFanSupply = 0x3C0,
    kMeasPsuAux = 0x3E0,
    kClaim = 0x400,
    kInfo = 0x420,
    kLogData = 0x500,
    kFwControl = 0x600,
    kFwData = 0x620,
    kFwStatus = 0x640,
};

constexpr std::uint8_t kAllNodes = 0;
constexpr std::uint8_t kAllSupplies = 16;  // accepted by nodes of type 32 only
constexpr std::uint8_t kReservedAddress = 31;

enum class NodeType : std::uint8_t { kUnknown = 0, kPa1 = 1, kPa2 = 2, kPa3 = 3, kPa4 = 4, kDriver = 5, kPowerSupply = 32, kFanBoard = 48 };

enum class Order : std::uint8_t {
    kInhibit = 0,
    kSetState = 1,
    kSetLimit = 2,
    kGateTrim = 3,
    kClearFault = 4,
    kReadInfo = 5,
    kReadLog = 6,
    kAckAlarm = 7,
    kPsuSetVoltage = 8,
    kPsuSetCurrentLimit = 9,
    kPsuOutput = 10,
    kFanSet = 11,
    kRequestClaim = 12,
};

enum class Result : std::uint8_t {
    kAccepted = 0,
    kWrongState = 1,
    kOutOfLimits = 2,
    kFaultPresent = 3,
    kHardwareCut = 4,
    kUnknownOrder = 5,
    kBusy = 6,
    kIncompatible = 7,
};

enum class Severity : std::uint8_t { kInfo = 0, kWarning = 1, kError = 2, kCritical = 3 };

enum class Alarm : std::uint16_t {
    kHostLost = 0x0001,
    kConfigInvalid = 0x0002,
    kSensorInvalid = 0x0003,
    kNodeReset = 0x0004,
    kHardwareTrip = 0x0101,
    kOvervoltage = 0x0102,
    kUndervoltage = 0x0103,
    kOvercurrent = 0x0104,
    kReflectedPower = 0x0105,
    kOvertemperature = 0x0106,
    kGateDeviation = 0x0107,
    kBiasCurrentOutOfRange = 0x0108,
    kHalfImbalance = 0x0109,
    kDerateRequest = 0x010A,
    kPsuOutputFault = 0x0201,
    kPsuOvertemperature = 0x0202,
    kPsuInputLost = 0x0203,
    kPsuCeilingMismatch = 0x0204,
    kFanStopped = 0x0301,
    kFanSlow = 0x0302,
    kFanOvercurrent = 0x0303,
    kFanSupplyOutOfRange = 0x0304,
    kFanAirflowLow = 0x0305,
};

constexpr std::uint8_t kAlarmLatched = 1;
constexpr std::uint8_t kAlarmHardwareCut = 2;
constexpr std::uint8_t kAlarmActive = 4;

struct FieldSpec {
    const char* name;
    std::uint8_t offset;
    std::uint8_t size;  // bytes; 0 ends a list
    bool is_signed;
};

struct MessageSpec {
    Msg message;
    const char* name;
    FieldSpec fields[7];
};

// The layout of every message, in the order of the catalog. The bytes no field names are zero.
inline constexpr MessageSpec kMessages[] = {
    {Msg::kAlarm, "ALARM", {{"code", 0, 2, false}, {"severity", 2, 1, false}, {"flags", 3, 1, false}, {"number", 4, 2, false}, {"value", 6, 2, false}}},
    {Msg::kInhibit, "INHIBIT", {{"reason", 0, 1, false}, {"counter", 1, 1, false}}},
    {Msg::kCommand, "COMMAND", {{"order", 0, 1, false}, {"counter", 1, 1, false}, {"parameter", 2, 2, false}, {"value", 4, 4, false}}},
    {Msg::kCommandAck, "COMMAND_ACK", {{"order", 0, 1, false}, {"counter", 1, 1, false}, {"result", 2, 1, false}, {"detail", 3, 1, false}, {"value", 4, 4, false}}},
    {Msg::kHostHeartbeat, "HOST_HEARTBEAT", {{"counter", 0, 2, false}, {"equipment_state", 2, 1, false}, {"flags", 3, 1, false}, {"boot", 4, 2, false}, {"version_major", 6, 1, false}, {"version_minor", 7, 1, false}}},
    {Msg::kNodeHeartbeat, "NODE_HEARTBEAT", {{"counter", 0, 2, false}, {"state", 2, 1, false}, {"flags", 3, 1, false}, {"boot", 4, 2, false}, {"active_faults", 6, 1, false}, {"version_major", 7, 1, false}}},
    {Msg::kMeasDc, "MEAS_DC", {{"drain_voltage", 0, 2, false}, {"current_a", 2, 2, false}, {"current_b", 4, 2, false}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasRf, "MEAS_RF", {{"forward", 0, 2, false}, {"reflected", 2, 2, false}, {"drive", 4, 2, false}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasThermal, "MEAS_THERMAL", {{"temperature_1", 0, 2, true}, {"temperature_2", 2, 2, true}, {"temperature_3", 4, 2, true}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasGate, "MEAS_GATE", {{"gate_a", 0, 2, true}, {"gate_b", 2, 2, true}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasPsu, "MEAS_PSU", {{"output_voltage", 0, 2, false}, {"output_current", 2, 2, false}, {"setpoint", 4, 2, false}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasFan, "MEAS_FAN", {{"fan", 0, 1, false}, {"applied", 1, 1, false}, {"speed", 2, 2, false}, {"current", 4, 2, false}, {"quality", 6, 1, false}, {"flags", 7, 1, false}}},
    {Msg::kMeasFanSupply, "MEAS_FAN_SUPPLY", {{"voltage", 0, 2, false}, {"current", 2, 2, false}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kMeasPsuAux, "MEAS_PSU_AUX", {{"voltage", 0, 2, false}, {"current", 2, 2, false}, {"driver_current", 4, 2, false}, {"quality", 6, 1, false}, {"sample", 7, 1, false}}},
    {Msg::kClaim, "CLAIM", {{"fingerprint", 0, 6, false}, {"node_type", 6, 1, false}, {"version_major", 7, 1, false}}},
    {Msg::kInfo, "INFO", {{"page", 0, 1, false}, {"data", 1, 7, false}}},
    {Msg::kLogData, "LOG_DATA", {{"record", 0, 2, false}, {"part", 2, 1, false}, {"data", 3, 5, false}}},
    {Msg::kFwControl, "FW_CONTROL", {{"operation", 0, 1, false}, {"argument_1", 1, 1, false}, {"argument_2", 2, 1, false}, {"argument_3", 3, 1, false}, {"value", 4, 4, false}}},
    {Msg::kFwData, "FW_DATA", {{"index", 0, 2, false}, {"data", 2, 6, false}}},
    {Msg::kFwStatus, "FW_STATUS", {{"state", 0, 1, false}, {"result", 1, 1, false}, {"first_index", 2, 2, false}, {"received", 4, 4, false}}},
};

inline std::uint16_t can_id(Msg message, std::uint8_t address) {
    return static_cast<std::uint16_t>(static_cast<std::uint16_t>(message) | (address & 0x1F));
}

inline CanFrame make_frame(Msg message, std::uint8_t address) {
    CanFrame frame;
    frame.id = can_id(message, address);
    return frame;
}

// Little-endian. A signed value is passed as its two's complement.
inline void put(CanFrame& frame, std::size_t offset, std::size_t size, std::uint64_t value) {
    for (std::size_t i = 0; i < size && offset + i < 8; ++i) frame.data[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
}

inline std::uint64_t get(const CanFrame& frame, std::size_t offset, std::size_t size) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < size && offset + i < 8; ++i) value |= static_cast<std::uint64_t>(frame.data[offset + i]) << (8 * i);
    return value;
}

inline const MessageSpec* spec_of(std::uint16_t base) {
    for (const MessageSpec& spec : kMessages) {
        if (static_cast<std::uint16_t>(spec.message) == base) return &spec;
    }
    return nullptr;
}

// false for what a receiver ignores and counts: not 8 bytes, a reserved class or address, an unknown message
// or an unused byte that is not zero.
inline bool parse(const CanFrame& frame, Msg& message, std::uint8_t& address) {
    if (frame.length != 8 || frame.id >= 0x800 || (frame.id & 0x1F) == kReservedAddress) return false;
    const MessageSpec* spec = spec_of(static_cast<std::uint16_t>(frame.id & ~0x1F));
    if (spec == nullptr) return false;
    unsigned used = 0;
    for (const FieldSpec& field : spec->fields) {
        for (std::uint8_t i = 0; i < field.size; ++i) used |= 1U << (field.offset + i);
    }
    for (unsigned i = 0; i < 8; ++i) {
        if ((used & (1U << i)) == 0 && frame.data[i] != 0) return false;
    }
    message = spec->message;
    address = static_cast<std::uint8_t>(frame.id & 0x1F);
    return true;
}

// A measurement as the node has it, in the units of its frame. One that is not valid is never sent as a value.
struct Reading {
    std::int32_t raw = 0;
    bool valid = false;
};

// Up to three readings in the order of the message, with their quality bits. An invalid one travels as zero
// with its bit clear; a value that does not fit is held at the limit and marks the frame as saturated.
inline CanFrame measurement(Msg message, std::uint8_t address, const Reading (&values)[3], std::uint8_t sample) {
    CanFrame frame = make_frame(message, address);
    const bool is_signed = message == Msg::kMeasThermal || message == Msg::kMeasGate;
    std::uint8_t quality = 0;
    for (std::size_t i = 0; i < 3; ++i) {
        if (!values[i].valid) continue;
        const std::int32_t low = is_signed ? -32768 : 0;
        const std::int32_t high = is_signed ? 32767 : 65535;
        std::int32_t raw = values[i].raw;
        if (raw < low || raw > high) {
            raw = raw < low ? low : high;
            quality |= 1U << 3;
        }
        quality |= static_cast<std::uint8_t>(1U << i);
        put(frame, 2 * i, 2, static_cast<std::uint16_t>(raw));
    }
    frame.data[6] = quality;
    frame.data[7] = sample;
    return frame;
}

}  // namespace synwave::firmware
