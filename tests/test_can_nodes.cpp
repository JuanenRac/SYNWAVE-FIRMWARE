// SYNWAVE-FIRMWARE - the SIMULATED fan board, amplifier module and power supply on a SIMULATED bus.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>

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

struct Bench {
    SimBus bus;
    SimHost host;
    SimPort fan_port, pa_port, psu_port;
    FanNode fans{fan_port, 0, "fan"};
    PaNode pa{pa_port, NodeType::kPa1, 0, "pa"};
    PsuNode psu{psu_port, 0, "psu"};

    Bench() {
        simulate(fans);
        simulate(pa);
        simulate(psu);
        bus.attach(host, host.port);
        bus.attach(fans, fan_port);
        bus.attach(pa, pa_port);
        bus.attach(psu, psu_port);
        start_at(fans, slot_pins(23), 0);
        start_at(pa, slot_pins(1), 0);
        start_at(psu, slot_pins(17), 0);
    }

    void run(std::uint32_t ms, unsigned stuck = kFans) {
        for (std::uint32_t i = 0; i < ms; ++i) {
            spin(fans, stuck);
            bus.step();
        }
    }

    // The result of the last order to an address, or -1 without an answer.
    int answer(std::uint8_t address, std::uint8_t counter) {
        run(5);
        const CanFrame* ack = host.last(Msg::kCommandAck, address);
        return ack != nullptr && ack->data[1] == counter ? ack->data[2] : -1;
    }

    int ask(std::uint8_t address, Order order, std::uint16_t parameter = 0, std::uint32_t value = 0) {
        return answer(address, host.order(address, order, parameter, value));
    }

    void bias() {
        run(1500);
        CHECK(ask(1, Order::kSetState, 0, 2) == 0);
        CHECK(ask(1, Order::kSetState, 0, 3) == 0);
    }
};

constexpr int kAccepted = 0;
int code(Result result) { return static_cast<int>(result); }

void amplifier() {
    Bench bench;
    CHECK(bench.pa.state() == NodeState::kBoot);
    bench.bias();
    CHECK(bench.pa.gates_biased());
    bench.pa.sensors.drive.raw = 500;
    bench.run(10);
    CHECK(bench.pa.state() == NodeState::kActive);
    bench.pa.sensors.flange.raw = 750;
    bench.run(200);
    CHECK(bench.pa.state() == NodeState::kDerated);
    CHECK(bench.pa.allowed_permille() < 1000 && bench.pa.allowed_permille() > 500);
    CHECK(bench.pa.alarm_active(Alarm::kDerateRequest));
    bench.pa.sensors.flange.raw = 350;
    bench.run(200);
    CHECK(bench.pa.state() == NodeState::kActive);

    CHECK(bench.ask(1, Order::kSetLimit, 0, 9000) == kAccepted);
    CHECK(bench.ask(1, Order::kSetLimit, 0, 9500) == code(Result::kOutOfLimits));  // it only goes down
    CHECK(bench.pa.power_limit() == 9000);

    bench.pa.sensors.reflected.raw = 2000;
    bench.run(200);
    CHECK(bench.pa.state() == NodeState::kFaultLatched && !bench.pa.gates_biased());
    CHECK(bench.host.count(Msg::kAlarm, 1) >= 1);
    CHECK(bench.ask(1, Order::kClearFault) == code(Result::kFaultPresent));
    bench.pa.sensors.reflected.raw = 0;
    CHECK(bench.ask(1, Order::kClearFault) == kAccepted);
    CHECK(bench.pa.state() == NodeState::kSafeOff);
    bench.run(3000);
    CHECK(bench.pa.state() == NodeState::kSafeOff);  // no way back on its own
}

void losing_the_host() {
    Bench bench;
    bench.bias();
    bench.host.beating = false;
    bench.run(190);
    CHECK(bench.pa.state() == NodeState::kBiased);
    bench.run(230);
    CHECK(bench.pa.state() == NodeState::kSafeOff);
    CHECK(bench.pa.alarm_active(Alarm::kHostLost));
    bench.host.beating = true;
    bench.run(300);
    CHECK(bench.pa.state() == NodeState::kSafeOff);

    bench.bias();
    bench.host.boot = 2;  // the compute module restarted
    bench.run(200);
    CHECK(bench.pa.state() == NodeState::kSafeOff);
}

void orders() {
    Bench bench;
    bench.run(1500);
    // A repeated order answers the same without acting again; a reused counter with other content is refused.
    CanFrame order = make_frame(Msg::kCommand, 1);
    order.data[0] = static_cast<std::uint8_t>(Order::kSetState);
    order.data[1] = 200;
    order.data[4] = 2;
    bench.host.port.send(order, false);
    CHECK(bench.answer(1, 200) == kAccepted);
    bench.host.inhibit(1);
    bench.run(5);
    bench.host.port.send(order, false);
    CHECK(bench.answer(1, 200) == kAccepted);
    CHECK(bench.pa.state() == NodeState::kSafeOff);
    order.data[4] = 3;
    bench.host.port.send(order, false);
    CHECK(bench.answer(1, 200) == code(Result::kUnknownOrder));

    CHECK(bench.ask(1, Order::kReadInfo) == kAccepted);
    CHECK(bench.host.last(Msg::kInfo, 1) != nullptr);
    CHECK(bench.ask(1, Order::kReadLog) == code(Result::kUnknownOrder));
    CHECK(bench.ask(1, Order::kGateTrim) == code(Result::kWrongState));
    CHECK(bench.ask(1, Order::kFanSet, 1, 50) == code(Result::kUnknownOrder));

    bench.host.version_major = 1;
    bench.run(200);
    CHECK(bench.ask(1, Order::kSetState, 0, 2) == code(Result::kIncompatible));
    bench.host.inhibit(1);
    bench.run(5);
    CHECK(bench.host.last(Msg::kCommandAck, 1)->data[2] == 0);

    const std::uint32_t ignored = bench.pa.ignored_frames();
    CanFrame reserved;
    reserved.id = 0x701;
    bench.host.port.send(reserved, false);
    bench.run(5);
    CHECK(bench.pa.ignored_frames() == ignored + 1);
}

void supply() {
    Bench bench;
    bench.run(1500);
    CHECK(bench.ask(17, Order::kSetState, 0, 2) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuOutput, 0, 1) == code(Result::kWrongState));  // the 48 V output goes first
    CHECK(bench.ask(17, Order::kPsuOutput, 1, 1) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuSetVoltage, 0, 6000) == code(Result::kOutOfLimits));
    CHECK(bench.ask(17, Order::kPsuSetVoltage, 0, 3500) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuOutput, 0, 1) == kAccepted);
    bench.run(2000);
    CHECK(bench.psu.applied_voltage() > 3150 && bench.psu.applied_voltage() < 3250);  // 1 V/s from 30 V
    bench.run(4000);
    CHECK(bench.psu.applied_voltage() == 3500);
    CHECK(bench.ask(17, Order::kPsuOutput, 1, 0) == code(Result::kWrongState));
    bench.host.inhibit(kAllSupplies);
    bench.run(200);
    CHECK(!bench.psu.main_on() && bench.psu.aux_on());
    CHECK(bench.psu.applied_voltage() < 3500 && bench.psu.applied_voltage() > 0);
    bench.run(4000);
    CHECK(bench.psu.applied_voltage() == 0);

    CHECK(bench.ask(17, Order::kPsuOutput, 0, 1) == kAccepted);
    bench.host.beating = false;
    bench.run(5000);
    CHECK(!bench.psu.main_on() && bench.psu.applied_voltage() == 0);
    bench.host.beating = true;
    bench.run(300);
    CHECK(!bench.psu.main_on());

    CHECK(bench.ask(17, Order::kSetState, 0, 2) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuOutput, 0, 1) == kAccepted);
    bench.psu.sensors.output_fault = true;
    bench.run(5);
    CHECK(bench.psu.state() == NodeState::kFaultLatched && !bench.psu.main_on() && bench.psu.applied_voltage() == 0);

    Bench unknown;
    unknown.psu.limits.ceiling = 0;
    unknown.run(1500);
    CHECK(unknown.ask(17, Order::kPsuOutput, 0, 1) == code(Result::kOutOfLimits));
    CHECK(unknown.psu.alarm_active(Alarm::kPsuCeilingMismatch) && !unknown.psu.main_on());
}

void fan_board() {
    Bench bench;
    bench.run(100);
    CHECK(bench.fans.duty(0) == 100 && bench.fans.duty(5) == 0);  // one fan every half second
    bench.run(2500);
    CHECK(bench.fans.duty(5) == 100);
    bench.run(3000);
    CHECK(bench.fans.mode() == FanMode::kFull);  // no order yet
    CHECK(bench.ask(23, Order::kFanSet, 0x3F, 0) == code(Result::kOutOfLimits));
    CHECK(bench.ask(23, Order::kFanSet, 0x3F, 40) == kAccepted);
    bench.run(10);
    CHECK(bench.fans.mode() == FanMode::kRun && bench.fans.duty(0) == 40);
    bench.host.inhibit(kAllNodes);
    bench.run(10);
    CHECK(bench.fans.duty(0) == 40);
    bench.host.inhibit(kAllSupplies);
    bench.run(10);
    CHECK(bench.fans.duty(0) == 40);
    bench.run(3100);
    CHECK(bench.fans.duty(0) == 100);  // no new order for 3 s

    CHECK(bench.ask(23, Order::kFanSet, 0x3F, 40) == kAccepted);
    bench.host.beating = false;
    bench.run(420);
    CHECK(bench.fans.duty(0) == 100);
    bench.host.beating = true;
    bench.run(200);

    for (int second = 0; second < 5; ++second) {
        bench.host.order(23, Order::kFanSet, 0x3F, 40);
        bench.run(1000, 2);
    }
    CHECK(bench.fans.flags_of(2) == 1 && bench.fans.alarm_active(Alarm::kFanStopped));
    CHECK(bench.ask(23, Order::kClearFault) == code(Result::kFaultPresent));
    for (unsigned fan = 0; fan < kFans; ++fan) CHECK(bench.fans.duty(fan) == 100);
    for (int second = 0; second < 12; ++second) {
        bench.host.order(23, Order::kFanSet, 0x3F, 40);
        bench.run(1000);
    }
    CHECK(bench.fans.flags_of(2) == 0 && !bench.fans.alarm_active(Alarm::kFanStopped));
    CHECK(bench.fans.duty(2) == 40);
    CHECK(bench.host.count(Msg::kMeasFan, 23) >= 6);

    bench.fans.sensors.supply_voltage.raw = 4000;
    bench.run(5);
    CHECK(bench.fans.alarm_active(Alarm::kFanSupplyOutOfRange));
    bench.fans.sensors.supply_voltage.raw = 0;
    bench.run(5);
    CHECK(bench.fans.alarm_active(Alarm::kFanSupplyOutOfRange));
}

void bus_off() {
    Bench bench;
    bench.bias();
    bench.pa.bus_off(bench.bus.now);
    CHECK(bench.pa.state() == NodeState::kSafeOff);
    bench.run(2000);
    CHECK(bench.pa.address_state() == AddressState::kOwned);
    CHECK(bench.pa.state() == NodeState::kSafeOff);

    // Without the bus the fans still go to full speed and the supply still ramps its main output down.
    CHECK(bench.ask(17, Order::kSetState, 0, 2) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuOutput, 1, 1) == kAccepted);
    CHECK(bench.ask(17, Order::kPsuOutput, 0, 1) == kAccepted);
    bench.run(4000);
    CHECK(bench.ask(23, Order::kFanSet, 0x3F, 40) == kAccepted);
    bench.run(10);
    CHECK(bench.fans.duty(0) == 40);
    bench.fans.bus_off(bench.bus.now);
    bench.psu.bus_off(bench.bus.now);
    bench.run(500);
    CHECK(bench.fans.duty(0) == 100);
    CHECK(!bench.psu.main_on() && bench.psu.applied_voltage() < 3000);
}

}  // namespace

int main() {
    amplifier();
    losing_the_host();
    orders();
    supply();
    fan_board();
    bus_off();
    std::printf(failures == 0 ? "OK\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
