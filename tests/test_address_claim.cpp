// SYNWAVE-FIRMWARE - winning an address and the table of states, on a SIMULATED bus.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "node_states.hpp"
#include "sim_can.hpp"

using namespace synwave::firmware;

static int failures = 0;
#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            std::printf("FAIL line %d: %s\n", __LINE__, #condition);   \
            ++failures;                                                \
        }                                                              \
    } while (false)

namespace {

struct Module {
    Module(const std::string& serial, std::uint8_t address) : node(port, NodeType::kPa1, 0, serial), pins(slot_pins(address)) { simulate(node); }
    void join(SimBus& bus) {
        bus.attach(node, port);
        start_at(node, pins, bus.now);
    }
    SimPort port;
    PaNode node;
    std::uint8_t pins;
};

void positions() {
    const auto read = [](std::uint8_t pins, Board board) {
        const std::uint8_t reads[3] = {pins, pins, pins};
        return read_position(reads, board);
    };
    for (std::uint8_t address = 0; address < 32; ++address) {
        const bool pa = read(slot_pins(address), Board::kPa).valid;
        CHECK(pa == ((address >= 1 && address <= 6) || (address >= 9 && address <= 14)));
        CHECK(read(slot_pins(address), Board::kDriver).valid == (address == 7 || address == 15));
        CHECK(read(slot_pins(address), Board::kPowerSupply).valid == ((address >= 17 && address <= 22) || (address >= 25 && address <= 30)));
        CHECK(read(slot_pins(address), Board::kFan).valid == (address == 23));
        CHECK(!read(static_cast<std::uint8_t>(slot_pins(address) ^ 0x20), Board::kPa).valid);  // one wrong contact
    }
    CHECK(!read(0x3F, Board::kPa).valid);
    CHECK(!read(0x00, Board::kPa).valid);
    CHECK(read(0x3F, Board::kPowerSupply).address == 24);
    CHECK(read(0x3F, Board::kFan).address == 8);
    const std::uint8_t moving[3] = {slot_pins(1), slot_pins(2), slot_pins(1)};
    CHECK(!read_position(moving, Board::kPa).valid);
}

// Nobody speaks before owning its address, and two nodes in one slot both fall silent within a second.
void duplicate(std::uint32_t delay) {
    SimBus bus;
    SimHost host;
    bus.attach(host, host.port);
    Module first("chip-a", 2);
    Module second("chip-b", 2);
    first.join(bus);
    bus.run(delay);
    second.join(bus);
    const std::uint32_t joined = bus.now;
    bus.run(1000);
    CHECK(first.node.address_state() == AddressState::kConflict);
    CHECK(second.node.address_state() == AddressState::kConflict);
    CHECK(!first.node.gates_biased() && !second.node.gates_biased());
    std::size_t after = 0;
    for (const auto& item : host.heard) {
        if (item.frame.id == can_id(Msg::kNodeHeartbeat, 2) && item.at > joined + 1000) ++after;
        if (delay == 0) CHECK(item.frame.id == can_id(Msg::kClaim, 2));
    }
    CHECK(after == 0);
    const std::size_t beats = host.count(Msg::kNodeHeartbeat, 2);
    bus.run(5000);
    CHECK(host.count(Msg::kNodeHeartbeat, 2) == beats);
}

void alone_and_crowd() {
    SimBus lonely;
    Module one("chip-a", 1);
    one.join(lonely);
    lonely.run(3000);
    CHECK(one.node.address_state() == AddressState::kClaiming);  // nobody acknowledges: it keeps quiet

    SimBus bus;
    SimHost host;
    bus.attach(host, host.port);
    std::vector<std::unique_ptr<SimPort>> ports;
    std::vector<std::unique_ptr<CanNode>> nodes;
    const auto add = [&](std::unique_ptr<CanNode> node, std::uint8_t address) {
        bus.attach(*node, *ports.back());
        start_at(*node, slot_pins(address), 0);
        nodes.push_back(std::move(node));
    };
    for (std::uint8_t address = 1; address < 31; ++address) {
        const std::string serial = "chip-" + std::to_string(address);
        ports.push_back(std::make_unique<SimPort>());
        if (address == 23) {
            add(std::make_unique<FanNode>(*ports.back(), std::uint8_t{0}, serial), address);
        } else if ((address >= 1 && address <= 7) || (address >= 9 && address <= 15)) {
            add(std::make_unique<PaNode>(*ports.back(), address % 8 == 7 ? NodeType::kDriver : NodeType::kPa1, std::uint8_t{0}, serial), address);
        } else if ((address >= 17 && address <= 22) || address >= 25) {
            add(std::make_unique<PsuNode>(*ports.back(), std::uint8_t{0}, serial), address);
        } else {
            ports.pop_back();
        }
    }
    CHECK(nodes.size() == 27);
    bus.run(2000);
    for (const auto& node : nodes) {
        CHECK(node->address_state() == AddressState::kOwned);
        CHECK(host.count(Msg::kNodeHeartbeat, node->address()) > 0);
    }
}

void conflict_recovery() {
    SimBus bus;
    SimHost host;
    bus.attach(host, host.port);
    Module first("chip-a", 3);
    Module second("chip-b", 3);
    first.join(bus);
    const std::size_t at = bus.members.size();
    bus.run(600);
    second.join(bus);
    bus.run(1000);
    CHECK(first.node.address_state() == AddressState::kConflict);
    bus.members[at + 0].connected = false;  // the second module is taken out
    host.order(3, Order::kRequestClaim);
    bus.run(1000);
    CHECK(first.node.address_state() == AddressState::kConflict);  // not quiet for long enough
    bus.run(10000);
    host.order(3, Order::kRequestClaim);
    bus.run(1000);
    CHECK(first.node.address_state() == AddressState::kOwned);
}

void no_position() {
    SimBus bus;
    SimHost host;
    bus.attach(host, host.port);
    Module loose("chip-a", 1);
    loose.pins = 0x3F;
    loose.join(bus);
    bus.run(6000);
    CHECK(loose.node.address() == 8);
    CHECK(loose.node.address_state() == AddressState::kConflict);
    CHECK(host.count(Msg::kClaim, 8) >= 2);
    CHECK(host.count(Msg::kClaim, 8) == host.heard.size());
}

void states() {
    const Conditions all{true, true, true, true, true};
    NodeMachine machine;
    CHECK(machine.set_state(1, all) == Result::kWrongState);  // still booting
    machine.boot_done(true);
    CHECK(machine.state() == NodeState::kSafeOff);
    CHECK(machine.set_state(3, all) == Result::kWrongState);  // not from SAFE_OFF
    CHECK(machine.set_state(4, all) == Result::kOutOfLimits);
    CHECK(machine.set_state(2, {}) == Result::kWrongState);
    CHECK(machine.set_state(2, all) == Result::kAccepted);
    CHECK(machine.set_state(3, {true, true, false, true, true}) == Result::kHardwareCut);
    CHECK(machine.set_state(3, {true, true, true, false, true}) == Result::kWrongState);
    CHECK(!machine.loop_opened() && machine.state() == NodeState::kReady);  // not a fault while not biased
    CHECK(machine.set_state(3, all) == Result::kAccepted);
    machine.drive(true, 100);
    CHECK(machine.state() == NodeState::kActive);
    machine.derate(true);
    CHECK(machine.state() == NodeState::kDerated);
    machine.derate(false);
    CHECK(machine.state() == NodeState::kActive);
    machine.drive(false, 1099);
    CHECK(machine.state() == NodeState::kActive);
    machine.drive(false, 1100);
    CHECK(machine.state() == NodeState::kBiased);
    machine.bias_withdrawn();
    CHECK(machine.state() == NodeState::kReady);
    machine.set_state(3, all);
    CHECK(machine.loop_opened() && machine.state() == NodeState::kFaultLatched);
    machine.safe_off();
    CHECK(machine.state() == NodeState::kFaultLatched);
    CHECK(machine.set_state(1, all) == Result::kWrongState);
    CHECK(machine.set_state(2, all) == Result::kFaultPresent);
    CHECK(machine.clear_fault(true) == Result::kFaultPresent);
    CHECK(machine.clear_fault(false) == Result::kAccepted && machine.state() == NodeState::kSafeOff);
    CHECK(machine.clear_fault(false) == Result::kWrongState);
    machine.safe_off();
    machine.drive(true, 5000);
    CHECK(machine.state() == NodeState::kSafeOff);  // nothing goes up on its own

    NodeMachine broken;
    broken.boot_done(false);
    CHECK(broken.state() == NodeState::kFaultLatched);
}

}  // namespace

int main() {
    positions();
    duplicate(0);
    duplicate(20);
    duplicate(600);
    alone_and_crowd();
    conflict_recovery();
    no_position();
    states();
    std::printf(failures == 0 ? "OK\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
