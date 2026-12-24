// SYNWAVE-FIRMWARE - a SIMULATED bus and host, for the tests and the simulator on a PC.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Nothing here touches a real bus, and every value is invented. One step is one millisecond. Two senders of one
// identifier with different data in the same step both get an error, and a sender alone gets no acknowledgement.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <vector>

#include "can_node.hpp"
#include "fan_node.hpp"
#include "pa_node.hpp"
#include "psu_node.hpp"

namespace synwave::firmware {

class SimPort : public CanPort {
public:
    bool send(const CanFrame& frame, bool) override {
        queue.push_back(frame);
        return true;
    }
    std::vector<CanFrame> queue;
};

class SimBus {
public:
    struct Member {
        CanEndpoint* endpoint;
        SimPort* port;
        bool connected = true;
    };

    std::size_t attach(CanEndpoint& endpoint, SimPort& port) {
        members.push_back({&endpoint, &port, true});
        return members.size() - 1;
    }

    void step() {
        for (Member& member : members) member.endpoint->tick(now);
        struct Sent {
            CanFrame frame;
            std::size_t from;
            bool ok;
        };
        std::vector<Sent> sent;
        std::size_t listeners = 0;
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (members[i].connected) {
                ++listeners;
                for (const CanFrame& frame : members[i].port->queue) sent.push_back({frame, i, true});
            }
            members[i].port->queue.clear();
        }
        for (Sent& a : sent) {
            if (listeners < 2) a.ok = false;
            for (const Sent& b : sent) {
                if (a.from != b.from && a.frame.id == b.frame.id && std::memcmp(a.frame.data, b.frame.data, 8) != 0) a.ok = false;
            }
        }
        for (const Sent& item : sent) {
            members[item.from].endpoint->sent(item.frame, item.ok, now);
            if (!item.ok) {
                ++errors;
                continue;
            }
            if (lose && lose(item.frame)) continue;  // acknowledged on the wire and lost by the receiver
            for (std::size_t i = 0; i < members.size(); ++i) {
                if (i != item.from && members[i].connected) members[i].endpoint->receive(item.frame, now);
            }
        }
        ++now;
    }

    void run(std::uint32_t ms) {
        for (std::uint32_t i = 0; i < ms; ++i) step();
    }

    std::function<bool(const CanFrame&)> lose;
    std::vector<Member> members;
    std::uint32_t now = 0;
    std::uint32_t errors = 0;
};

// The host: a heartbeat every 100 ms, orders, and a record of what the nodes said.
class SimHost : public CanEndpoint {
public:
    struct Heard {
        CanFrame frame;
        std::uint32_t at;
    };

    void receive(const CanFrame& frame, std::uint32_t now) override { heard.push_back({frame, now}); }
    void sent(const CanFrame&, bool, std::uint32_t) override {}

    void tick(std::uint32_t now) override {
        if (!beating || !beat_.due(now, 100)) return;
        CanFrame frame = make_frame(Msg::kHostHeartbeat, kAllNodes);
        put(frame, 0, 2, ++counter_);
        frame.data[3] = static_cast<std::uint8_t>((bias_permitted ? kHostBiasPermitted : 0) | (service ? kHostService : 0));
        put(frame, 4, 2, boot);
        frame.data[6] = version_major;
        port.send(frame, false);
    }

    // Returns the counter of the order, to find its answer.
    std::uint8_t order(std::uint8_t address, Order what, std::uint16_t parameter = 0, std::uint32_t value = 0) {
        CanFrame frame = make_frame(Msg::kCommand, address);
        frame.data[0] = static_cast<std::uint8_t>(what);
        frame.data[1] = ++order_counter_;
        put(frame, 2, 2, parameter);
        put(frame, 4, 4, value);
        port.send(frame, false);
        return order_counter_;
    }

    void inhibit(std::uint8_t address) {
        CanFrame frame = make_frame(Msg::kInhibit, address);
        frame.data[1] = ++order_counter_;
        port.send(frame, false);
    }

    std::size_t count(Msg message, std::uint8_t address) const {
        std::size_t n = 0;
        for (const Heard& item : heard) n += item.frame.id == can_id(message, address) ? 1 : 0;
        return n;
    }

    const CanFrame* last(Msg message, std::uint8_t address) const {
        for (auto item = heard.rbegin(); item != heard.rend(); ++item) {
            if (item->frame.id == can_id(message, address)) return &item->frame;
        }
        return nullptr;
    }

    SimPort port;
    std::vector<Heard> heard;
    bool beating = true;
    bool bias_permitted = true;
    bool service = false;
    std::uint16_t boot = 1;
    std::uint8_t version_major = 0;

private:
    Every beat_;
    std::uint16_t counter_ = 0;
    std::uint8_t order_counter_ = 0;
};

// The six contacts of a slot with their odd parity.
inline std::uint8_t slot_pins(std::uint8_t address) {
    unsigned ones = 0;
    for (unsigned bit = 0; bit < 5; ++bit) ones += (address >> bit) & 1U;
    return static_cast<std::uint8_t>(address | (ones % 2 == 0 ? 0x20 : 0));
}

inline void start_at(CanNode& node, std::uint8_t pins, std::uint32_t now) {
    const std::uint8_t reads[3] = {pins, pins, pins};
    node.start(reads, now);
}

// Invented figures of a healthy module: they describe no real amplifier, supply or fan.
inline void simulate(PaNode& node) {
    node.set_limits({true, 6000, 3000, 700, 850, 1000, 10000, 10});
    node.sensors = {{5000, true}, {200, true}, {200, true}, {0, true}, {0, true}, {0, true},
                    {350, true}, {330, true}, {320, true}, {2500, true}, {2500, true}, true, false};
}

inline void simulate(PsuNode& node) {
    node.limits = {3000, 5500, 8000, 900};
    node.sensors = {{0, true}, {350, true}, {330, true}, {4800, true}, {100, true}, {50, true}, true, false, false};
}

inline void simulate(FanNode& node) {
    node.curve = {{1000, 2000, 3000, 4000, 5000}, 100, 4400, 5200};
    for (unsigned fan = 0; fan < kFans; ++fan) {
        node.sensors.speed[fan] = {5000, true};
        node.sensors.current[fan] = {90, true};
    }
    node.sensors.supply_voltage = {4800, true};
    node.sensors.supply_current = {540, true};
    node.sensors.inlet = {250, true};
    node.sensors.board = {300, true};
    node.sensors.outlet = {320, true};
}

// The simulated fans follow what the board applies.
inline void spin(FanNode& node, unsigned stuck = kFans) {
    for (unsigned fan = 0; fan < kFans; ++fan) {
        node.sensors.speed[fan].raw = fan == stuck ? 0 : node.curve.expected_rpm(node.duty(fan));
    }
}

}  // namespace synwave::firmware
