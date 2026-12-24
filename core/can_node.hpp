// SYNWAVE-FIRMWARE - what every node on the bus does: its address, its heartbeat, orders and alarms.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// A node takes orders from the host only, addressed to it, to all, or (power supplies) to all supplies.
// No memory is taken after it is built.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "address_claim.hpp"
#include "can_protocol.hpp"

namespace synwave::firmware {

constexpr std::uint32_t kHostTimeoutMs = 300;
constexpr std::uint32_t kNodeHeartbeatMs = 100;
constexpr std::uint32_t kAlarmRepeatMs = 1000;
constexpr std::uint32_t kSendOffsetMs = 3;  // times the address, so that the nodes do not all speak at once

class CanPort {
public:
    virtual ~CanPort() = default;
    // false when the queue is full. A one shot frame is not repeated by the controller when it fails.
    virtual bool send(const CanFrame& frame, bool one_shot) = 0;
};

// Something on the bus: a node, or the simulated host.
class CanEndpoint {
public:
    virtual ~CanEndpoint() = default;
    virtual void receive(const CanFrame& frame, std::uint32_t now) = 0;
    virtual void sent(const CanFrame& frame, bool ok, std::uint32_t now) = 0;
    virtual void tick(std::uint32_t now) = 0;
};

// True once every `period` milliseconds.
struct Every {
    std::uint32_t next = 0;
    bool due(std::uint32_t now, std::uint32_t period) {
        if (static_cast<std::int32_t>(now - next) < 0) return false;
        next += period;
        if (static_cast<std::int32_t>(now - next) >= 0) next = now + period;
        return true;
    }
};

struct OrderReply {
    Result result = Result::kUnknownOrder;
    std::uint32_t value = 0;  // what was applied, read back, never what was asked for
    std::uint8_t detail = 0;
};

class CanNode : public CanEndpoint {
public:
    CanNode(CanPort& port, Board board, NodeType type, std::uint8_t version_major, const std::string& chip_serial)
        : port_(port), board_(board), type_(type), version_major_(version_major), fingerprint_(fingerprint_of(chip_serial)) {}

    void start(const std::uint8_t (&position_reads)[3], std::uint32_t now) {
        for (unsigned i = 0; i < 3; ++i) position_[i] = position_reads[i];  // kept for a claim after bus-off
        claim_.start(read_position(position_, board_), fingerprint_, now);
        ++boot_;
        bus_off_wait_ = 0;
        have_last_ = false;
        started_ = true;
        was_owned_ = false;
        bus_off_ = false;
    }

    void receive(const CanFrame& frame, std::uint32_t now) override {
        if (!started_ || bus_off_) return;
        Msg message{};
        std::uint8_t address = 0;
        if (!parse(frame, message, address)) {
            ++ignored_;
            return;
        }
        if (message == Msg::kClaim) {
            if (address == claim_.address() && claim_.heard(get(frame, 0, 6), now)) on_conflict(now);
            return;
        }
        if (!for_me(address)) return;
        if (message == Msg::kHostHeartbeat) {
            host_heartbeat(frame, now);
        } else if (message == Msg::kInhibit) {
            on_inhibit(now);
            acknowledge(static_cast<std::uint8_t>(Order::kInhibit), frame.data[1], {Result::kAccepted, 0, 0});
        } else if (message == Msg::kCommand) {
            command(frame, now);
        }
    }

    void sent(const CanFrame& frame, bool ok, std::uint32_t now) override {
        if ((frame.id & ~0x1F) == static_cast<std::uint16_t>(Msg::kClaim)) claim_.sent(ok, now);
    }

    void tick(std::uint32_t now) override {
        if (!started_) return;
        if (bus_off_) {
            if (now - bus_off_at_ < bus_off_wait_) {
                run(now);  // ramps and protections go on without the bus
                return;
            }
            bus_off_ = false;
            claim_.start(read_position(position_, board_), fingerprint_, now);
            was_owned_ = false;
        }
        if (claim_.tick(now)) send_claim(now);
        if (host_seen_ && !host_lost_ && now - host_at_ >= kHostTimeoutMs) {
            host_lost_ = true;
            on_host_lost(now);
            raise(Alarm::kHostLost, Severity::kError, static_cast<std::uint16_t>(kHostTimeoutMs), 0);
        }
        run(now);
        if (!claim_.owned()) {
            was_owned_ = false;
            return;
        }
        if (!was_owned_) {
            was_owned_ = true;
            const std::uint32_t first = now + claim_.address() * kSendOffsetMs;
            heartbeat_.next = first;
            start_reporting(first);
        }
        if (heartbeat_.due(now, kNodeHeartbeatMs)) send_heartbeat();
        send_alarms(now);
        report(now);
    }

    // The controller left the bus: safe, and after a wait that doubles up to 30 s it claims again.
    void bus_off(std::uint32_t now) {
        on_host_lost(now);
        bus_off_ = true;
        bus_off_at_ = now;
        bus_off_wait_ = bus_off_wait_ == 0 ? 1000 : bus_off_wait_ * 2 > 30000 ? 30000 : bus_off_wait_ * 2;
    }

    AddressState address_state() const { return claim_.state(); }
    std::uint8_t address() const { return claim_.address(); }
    std::uint64_t fingerprint() const { return fingerprint_; }
    bool host_fresh() const { return host_seen_ && !host_lost_; }
    bool bias_permitted() const { return host_fresh() && (host_flags_ & 1U) != 0; }
    std::uint32_t ignored_frames() const { return ignored_; }
    bool alarm_active(Alarm code) const {
        for (const Slot& slot : alarms_) {
            if (slot.active && slot.code == code) return true;
        }
        return false;
    }

protected:
    // What each kind of node adds.
    virtual void on_inhibit(std::uint32_t now) = 0;
    virtual void on_host_lost(std::uint32_t now) = 0;
    virtual void on_host_restarted(std::uint32_t now) { on_host_lost(now); }
    virtual void on_conflict(std::uint32_t now) { on_inhibit(now); }
    virtual OrderReply on_order(Order order, std::uint16_t parameter, std::uint32_t value, std::uint32_t now) = 0;
    virtual void run(std::uint32_t now) = 0;               // protections and ramps: in every address state
    virtual void start_reporting(std::uint32_t first) = 0;  // the address has just been won
    virtual void report(std::uint32_t now) = 0;             // measurements: only with the address won
    virtual std::uint8_t state_number() const = 0;
    virtual std::uint8_t state_flags() const = 0;

    void transmit(const CanFrame& frame) {
        if (claim_.owned() && !port_.send(frame, false)) ++dropped_;
    }

    void raise(Alarm code, Severity severity, std::uint16_t value, std::uint8_t flags) {
        Slot* free = nullptr;
        for (Slot& slot : alarms_) {
            if (slot.active && slot.code == code) {
                slot.value = value;
                return;
            }
            if (!slot.active && !slot.clearing && free == nullptr) free = &slot;
        }
        if (free == nullptr) {
            ++dropped_;
            return;
        }
        *free = Slot{code, severity, flags, value, ++alarm_number_, 0, true, false, false, false};
    }

    void drop(Alarm code) {
        for (Slot& slot : alarms_) {
            if (slot.active && slot.code == code) {
                slot.active = false;
                slot.clearing = true;
                slot.told = false;
            }
        }
    }

    std::uint8_t version_major() const { return version_major_; }

private:
    struct Slot {
        Alarm code = Alarm::kNodeReset;
        Severity severity = Severity::kInfo;
        std::uint8_t flags = 0;
        std::uint16_t value = 0;
        std::uint16_t number = 0;
        std::uint32_t told_at = 0;
        bool active = false;
        bool clearing = false;
        bool told = false;
        bool acknowledged = false;
    };

    bool for_me(std::uint8_t address) const {
        return address == claim_.address() || address == kAllNodes || (address == kAllSupplies && type_ == NodeType::kPowerSupply);
    }

    void send_claim(std::uint32_t now) {
        CanFrame frame = make_frame(Msg::kClaim, claim_.address());
        put(frame, 0, 6, fingerprint_);
        frame.data[6] = static_cast<std::uint8_t>(type_);
        frame.data[7] = version_major_;
        if (!port_.send(frame, true)) claim_.sent(false, now);
    }

    void send_heartbeat() {
        CanFrame frame = make_frame(Msg::kNodeHeartbeat, claim_.address());
        put(frame, 0, 2, ++heartbeat_counter_);
        frame.data[2] = state_number();
        frame.data[3] = state_flags();
        put(frame, 4, 2, boot_);
        std::uint8_t active = 0;
        for (const Slot& slot : alarms_) active = static_cast<std::uint8_t>(active + (slot.active ? 1 : 0));
        frame.data[6] = active;
        frame.data[7] = version_major_;
        transmit(frame);
    }

    void send_alarms(std::uint32_t now) {
        for (Slot& slot : alarms_) {
            const bool repeat = slot.active && !slot.acknowledged && now - slot.told_at >= kAlarmRepeatMs;
            if (!(slot.active || slot.clearing) || (slot.told && !repeat)) continue;
            CanFrame frame = make_frame(Msg::kAlarm, claim_.address());
            put(frame, 0, 2, static_cast<std::uint16_t>(slot.code));
            frame.data[2] = static_cast<std::uint8_t>(slot.severity);
            frame.data[3] = static_cast<std::uint8_t>(slot.flags | (slot.active ? kAlarmActive : 0));
            put(frame, 4, 2, slot.number);
            put(frame, 6, 2, slot.value);
            transmit(frame);
            slot.told = true;
            slot.told_at = now;
            slot.clearing = false;
        }
    }

    void host_heartbeat(const CanFrame& frame, std::uint32_t now) {
        const auto counter = static_cast<std::uint16_t>(get(frame, 0, 2));
        const auto boot = static_cast<std::uint16_t>(get(frame, 4, 2));
        if (host_seen_ && counter == host_counter_ && boot == host_boot_) return;  // a repeated counter is silence
        const bool restarted = host_seen_ && boot != host_boot_;
        host_seen_ = true;
        host_lost_ = false;
        host_counter_ = counter;
        host_boot_ = boot;
        host_major_ = frame.data[6];
        host_flags_ = frame.data[3];
        host_at_ = now;
        drop(Alarm::kHostLost);
        if (restarted) {
            have_last_ = false;
            on_host_restarted(now);
        }
    }

    void acknowledge(std::uint8_t order, std::uint8_t counter, const OrderReply& reply) {
        CanFrame frame = make_frame(Msg::kCommandAck, claim_.address());
        frame.data[0] = order;
        frame.data[1] = counter;
        frame.data[2] = static_cast<std::uint8_t>(reply.result);
        frame.data[3] = reply.detail;
        put(frame, 4, 4, reply.value);
        transmit(frame);
    }

    void command(const CanFrame& frame, std::uint32_t now) {
        const std::uint8_t number = frame.data[0];
        const std::uint8_t counter = frame.data[1];
        const auto order = static_cast<Order>(number);
        const auto parameter = static_cast<std::uint16_t>(get(frame, 2, 2));
        const auto value = static_cast<std::uint32_t>(get(frame, 4, 4));
        if (order == Order::kRequestClaim) {
            if (claim_.requested(now)) send_claim(now);
            return;
        }
        if (order == Order::kInhibit) {  // always carried out, repeated or not
            on_inhibit(now);
            acknowledge(number, counter, {Result::kAccepted, 0, 0});
            return;
        }
        if (!claim_.owned()) return;
        if (have_last_ && counter == last_.data[1] && number == last_.data[0]) {
            const bool same = std::memcmp(frame.data, last_.data, 8) == 0;
            acknowledge(number, counter, same ? last_reply_ : OrderReply{Result::kUnknownOrder, 0, 0});
            return;
        }
        OrderReply reply;
        const bool reads = order == Order::kReadInfo || order == Order::kReadLog;
        if (host_seen_ && host_major_ != version_major_ && !reads) {
            reply.result = Result::kIncompatible;
        } else if (order == Order::kAckAlarm) {
            reply.result = Result::kOutOfLimits;
            for (Slot& slot : alarms_) {
                if (slot.active && static_cast<std::uint16_t>(slot.code) == parameter) {
                    slot.acknowledged = true;
                    reply = {Result::kAccepted, parameter, 0};
                }
            }
        } else if (order == Order::kReadInfo) {
            reply.result = Result::kOutOfLimits;  // only page 0 is kept today
            if (parameter == 0) {
                reply = {Result::kAccepted, 0, 0};
                CanFrame info = make_frame(Msg::kInfo, claim_.address());
                info.data[1] = version_major_;
                info.data[4] = static_cast<std::uint8_t>(type_);
                transmit(info);
            }
        } else {
            reply = on_order(order, parameter, value, now);
        }
        last_ = frame;
        last_reply_ = reply;
        have_last_ = true;
        acknowledge(number, counter, reply);
    }

    CanPort& port_;
    Board board_;
    NodeType type_;
    std::uint8_t version_major_;
    std::uint64_t fingerprint_;
    AddressClaim claim_;
    Every heartbeat_;
    Slot alarms_[8];
    CanFrame last_;
    OrderReply last_reply_;
    std::uint8_t position_[3] = {};
    std::uint16_t boot_ = 0;
    std::uint16_t heartbeat_counter_ = 0;
    std::uint16_t alarm_number_ = 0;
    std::uint16_t host_counter_ = 0;
    std::uint16_t host_boot_ = 0;
    std::uint32_t host_at_ = 0;
    std::uint32_t bus_off_at_ = 0;
    std::uint32_t bus_off_wait_ = 0;
    std::uint32_t ignored_ = 0;
    std::uint32_t dropped_ = 0;
    std::uint8_t host_major_ = 0;
    std::uint8_t host_flags_ = 0;
    bool host_seen_ = false;
    bool host_lost_ = false;
    bool have_last_ = false;
    bool started_ = false;
    bool was_owned_ = false;
    bool bus_off_ = false;
};

}  // namespace synwave::firmware
