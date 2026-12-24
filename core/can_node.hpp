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
#include "fault_log.hpp"
#include "fw_update.hpp"
#include "node_states.hpp"

namespace synwave::firmware {

constexpr std::uint32_t kHostTimeoutMs = 300;
constexpr std::uint32_t kNodeHeartbeatMs = 100;
constexpr std::uint32_t kAlarmRepeatMs = 1000;
constexpr std::uint32_t kSendOffsetMs = 3;  // times the address, so that the nodes do not all speak at once
constexpr std::uint32_t kFwIdleMs = 10000;  // an update with no frame for this long is given up
constexpr std::uint32_t kCountersSaveMs = 3600000;
constexpr std::uint8_t kHostBiasPermitted = 1;
constexpr std::uint8_t kHostService = 2;  // the equipment is being serviced

// What the pages of INFO say and the node cannot know by itself. Zero is "not known", never a measurement.
struct NodeInfo {
    std::uint8_t minor = 0, patch = 0, board_revision = 0, limit_set = 0, image_slot = 0;
    std::uint32_t image_crc = 0;
    std::uint16_t security_counter = 0;
    std::uint32_t limits_crc = 0;
    std::uint32_t limits_version = 0;  // 3 bytes
    std::uint32_t calibration_crc = 0;
    std::uint16_t calibration_days = 0;  // since 2020-01-01
    std::uint8_t calibration_status = 0;  // 0 missing, 1 valid, 2 expired
};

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
        now_ = now;
        started_at_ = now;
        ++boot_;
        if (journal_ != nullptr) {
            ++counters_.starts;
            counters_.save(*counter_store_);
            boot_ = counters_.starts;
            counted_at_ = now;
            saved_at_ = now;
            record(Alarm::kNodeReset, Severity::kInfo, static_cast<std::uint16_t>(counters_.cause));
        }
        bus_off_wait_ = 0;
        have_last_ = false;
        started_ = true;
        was_owned_ = false;
        bus_off_ = false;
    }

    void receive(const CanFrame& frame, std::uint32_t now) override {
        if (!started_ || bus_off_) return;
        now_ = now;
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
        } else if ((message == Msg::kFwControl || message == Msg::kFwData) && address == claim_.address() && claim_.owned()) {
            firmware(message, frame, now);  // never by a group: one node at a time
        }
    }

    void sent(const CanFrame& frame, bool ok, std::uint32_t now) override {
        if ((frame.id & ~0x1F) == static_cast<std::uint16_t>(Msg::kClaim)) claim_.sent(ok, now);
    }

    void tick(std::uint32_t now) override {
        if (!started_) return;
        now_ = now;
        count_time(now);
        watch_update(now);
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

    // The update over the bus. Without it a node refuses every FW_CONTROL.
    void set_updater(FwReceiver* updater) { updater_ = updater; }
    // The fault log and the counters of life. Without them READ_LOG is not known.
    void set_journal(FaultLog* log, RecordStore* counters, ResetCause cause) {
        journal_ = log;
        counter_store_ = counters;
        counters_.load(*counters);
        counters_.cause = cause;
    }
    NodeInfo info;

    bool updating() const { return updater_ != nullptr && updater_->updating(); }
    bool on_trial() const { return updater_ != nullptr && updater_->loader().pending(); }
    // The node asks to be reset: a new image was activated, or the one on trial was not confirmed in time.
    bool reset_wanted() const { return reset_wanted_; }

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
    virtual bool outputs_off() const = 0;                  // nothing this node drives can feed the RF
    virtual void on_update(std::uint32_t) {}               // an update begins: to the safe side
    virtual void log_measures(std::uint16_t (&out)[kLogMeasures]) const = 0;

    std::uint8_t host_flags() const { return host_fresh() ? host_flags_ : 0; }

    static std::uint16_t logged(const Reading& value) {
        return value.valid ? static_cast<std::uint16_t>(value.raw) : kLogNotMeasured;
    }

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
        record(code, severity, value);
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
        frame.data[2] = updating() ? static_cast<std::uint8_t>(NodeState::kUpdate) : state_number();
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
        const bool turns_on = (order == Order::kSetState && value > static_cast<std::uint32_t>(NodeState::kSafeOff)) ||
                              (order == Order::kPsuOutput && value != 0);
        if (host_seen_ && host_major_ != version_major_ && !reads) {
            reply.result = Result::kIncompatible;
        } else if ((updating() && !reads && order != Order::kAckAlarm) || (on_trial() && turns_on)) {
            reply.result = Result::kBusy;  // nothing comes on during an update or before it is confirmed
        } else if (order == Order::kAckAlarm) {
            reply.result = Result::kOutOfLimits;
            for (Slot& slot : alarms_) {
                if (slot.active && static_cast<std::uint16_t>(slot.code) == parameter) {
                    slot.acknowledged = true;
                    reply = {Result::kAccepted, parameter, 0};
                }
            }
        } else if (order == Order::kReadInfo) {
            reply.result = Result::kOutOfLimits;
            if (send_info(parameter)) reply = {Result::kAccepted, parameter, 0};
        } else if (order == Order::kReadLog && journal_ != nullptr) {
            reply.result = Result::kOutOfLimits;  // no record of that number in the ring
            if (send_log(parameter)) reply = {Result::kAccepted, parameter, 0};
        } else {
            reply = on_order(order, parameter, value, now);
        }
        last_ = frame;
        last_reply_ = reply;
        have_last_ = true;
        acknowledge(number, counter, reply);
    }

    void record(Alarm code, Severity severity, std::uint16_t value) {
        if (journal_ == nullptr) return;
        LogEntry entry;
        entry.code = static_cast<std::uint16_t>(code);
        entry.severity = static_cast<std::uint8_t>(severity);
        entry.state = state_number();
        entry.value = value;
        entry.seconds = (now_ - started_at_) / 1000;
        entry.start = boot_;
        log_measures(entry.measures);
        if (journal_->add(entry) == 0) ++dropped_;
    }

    void count_time(std::uint32_t now) {
        if (journal_ == nullptr) return;
        while (now - counted_at_ >= 1000) {
            counted_at_ += 1000;
            ++counters_.seconds;
        }
        if (now - saved_at_ >= kCountersSaveMs) {
            saved_at_ = now;
            counters_.save(*counter_store_);
        }
    }

    bool send_info(std::uint16_t page) {
        CanFrame frame = make_frame(Msg::kInfo, claim_.address());
        frame.data[0] = static_cast<std::uint8_t>(page);
        switch (page) {
            case 0:
                frame.data[1] = version_major_;
                frame.data[2] = info.minor;
                frame.data[3] = info.patch;
                frame.data[4] = static_cast<std::uint8_t>(type_);
                frame.data[5] = info.board_revision;
                frame.data[6] = info.limit_set;
                frame.data[7] = info.image_slot;
                break;
            case 1:
                put(frame, 1, 4, info.image_crc);
                put(frame, 5, 2, info.security_counter);
                break;
            case 2:
                put(frame, 1, 4, info.limits_crc);
                put(frame, 5, 3, info.limits_version);
                break;
            case 3:
                put(frame, 1, 4, info.calibration_crc);
                put(frame, 5, 2, info.calibration_days);
                frame.data[7] = info.calibration_status;
                break;
            case 4:
                if (journal_ == nullptr) return false;
                put(frame, 1, 4, counters_.seconds / 3600);
                put(frame, 5, 2, counters_.starts);
                frame.data[7] = static_cast<std::uint8_t>(counters_.cause);
                break;
            case 5:
                if (journal_ == nullptr) return false;
                put(frame, 1, 4, journal_->saved());
                put(frame, 5, 2, journal_->oldest());
                break;
            default:
                return false;
        }
        transmit(frame);
        return true;
    }

    // The parameter holds the low 16 bits of the number: the newest record with them is meant.
    bool send_log(std::uint16_t low) {
        const std::uint32_t saved = journal_->saved();
        const std::uint32_t number = saved - static_cast<std::uint16_t>(saved - low);
        std::uint8_t data[kLogRecordBytes];
        if (!journal_->read(number, data)) return false;
        for (unsigned part = 0; part < kLogParts; ++part) {
            CanFrame frame = make_frame(Msg::kLogData, claim_.address());
            put(frame, 0, 2, low);
            frame.data[2] = static_cast<std::uint8_t>(part);
            for (unsigned i = 0; i < 5 && part * 5 + i < kLogRecordBytes; ++i) frame.data[3 + i] = data[part * 5 + i];
            transmit(frame);
        }
        return true;
    }

    void send_status(const FwStatus& status) {
        CanFrame frame = make_frame(Msg::kFwStatus, claim_.address());
        frame.data[0] = static_cast<std::uint8_t>(status.state);
        frame.data[1] = static_cast<std::uint8_t>(status.result);
        put(frame, 2, 2, status.first_index);
        put(frame, 4, 4, status.received);
        transmit(frame);
    }

    bool rf_inhibited() const { return host_fresh() && (host_flags_ & kHostBiasPermitted) == 0; }

    void firmware(Msg message, const CanFrame& frame, std::uint32_t now) {
        if (updater_ == nullptr) {
            if (message == Msg::kFwControl) send_status({FwState::kIdle, FwResult::kState, 0, 0});
            return;
        }
        fw_at_ = now;
        if (message == Msg::kFwData) {
            FwStatus status;
            if (updater_->data(static_cast<std::uint16_t>(get(frame, 0, 2)), frame.data + 2, status)) send_status(status);
            return;
        }
        const auto operation = static_cast<FwOperation>(frame.data[0]);
        if (operation != FwOperation::kAbort) {
            // CONFIRM keeps an image that is already running; everything else needs the outputs off as well.
            if (!rf_inhibited()) {
                send_status({updater_->state(), FwResult::kRfNotInhibited, 0, 0});
                return;
            }
            if (operation == FwOperation::kBegin && !outputs_off()) {
                send_status({updater_->state(), FwResult::kState, 0, 0});
                return;
            }
        }
        const FwStatus status = updater_->control(operation, frame.data[1], frame.data[2], frame.data[3],
                                                  static_cast<std::uint32_t>(get(frame, 4, 4)));
        if (operation == FwOperation::kBegin && updater_->updating()) on_update(now);
        send_status(status);
        if (operation == FwOperation::kActivate && updater_->activated()) reset_wanted_ = true;
    }

    void watch_update(std::uint32_t now) {
        if (updater_ == nullptr) return;
        if (updater_->loader().pending() && now - started_at_ >= kConfirmMs) reset_wanted_ = true;
        if (!updater_->updating() || updater_->activated()) return;
        if (!rf_inhibited()) {
            send_status(updater_->stop(host_fresh() ? FwResult::kRfNotInhibited : FwResult::kState));
        } else if (now - fw_at_ >= kFwIdleMs) {
            send_status(updater_->stop(FwResult::kState));
        }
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
    FwReceiver* updater_ = nullptr;
    FaultLog* journal_ = nullptr;
    RecordStore* counter_store_ = nullptr;
    LifeCounters counters_;
    std::uint32_t now_ = 0;
    std::uint32_t started_at_ = 0;
    std::uint32_t counted_at_ = 0;
    std::uint32_t saved_at_ = 0;
    std::uint32_t fw_at_ = 0;
    bool reset_wanted_ = false;
    std::uint8_t host_flags_ = 0;
    bool host_seen_ = false;
    bool host_lost_ = false;
    bool have_last_ = false;
    bool started_ = false;
    bool was_owned_ = false;
    bool bus_off_ = false;
};

}  // namespace synwave::firmware
