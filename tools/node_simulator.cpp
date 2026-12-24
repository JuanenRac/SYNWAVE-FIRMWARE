// SYNWAVE-FIRMWARE - SIMULATED nodes on a SIMULATED bus: a fan board, an amplifier module and a power supply.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// Every value is invented and every line says SIMULATED. No bus, pin or RF output exists here.
// Usage: node_simulator [none|fan_stop|duplicate|host_lost|hw_trip|update] [milliseconds]
// "update" sends an image signed with a throwaway key to the fan board and confirms it.

#include <cstdio>
#include <cstdlib>
#include <string>

#include "sim_update.hpp"

using namespace synwave::firmware;

namespace {

void print(const char* name, const CanNode& node, const SimHost& host) {
    static const char* const addresses[] = {"LISTEN", "CLAIMING", "OWNED", "CONFLICT"};
    const CanFrame* beat = host.last(Msg::kNodeHeartbeat, node.address());
    std::printf("SIMULATED %s address=%u %s last_reported_state=%d heartbeats=%zu alarms=%zu\n", name, static_cast<unsigned>(node.address()),
                addresses[static_cast<int>(node.address_state())], beat == nullptr ? -1 : static_cast<int>(beat->data[2]),
                host.count(Msg::kNodeHeartbeat, node.address()), host.count(Msg::kAlarm, node.address()));
}

// The fan board takes a new image over the bus, resets and is confirmed. Everything is SIMULATED.
int update() {
    SimPower power;
    SimFlash flash(&power);
    SimRecords state;
    const SimKey key;
    SimImage spec;
    spec.minor = 1;
    const std::vector<std::uint8_t> factory = sim_image(spec, key);
    flash.write(0, 0, factory.data(), factory.size());
    BootLoader loader(flash, state, Family::kFan, 1, key.keys());
    loader.boot();
    FwReceiver receiver(loader);

    SimBus bus;
    SimHost host;
    SimPort port;
    FanNode fans(port, 0, "SIMULATED-FAN");
    simulate(fans);
    fans.set_updater(&receiver);
    host.bias_permitted = false;  // the RF is inhibited for the update
    bus.attach(host, host.port);
    bus.attach(fans, port);
    start_at(fans, slot_pins(23), 0);
    bus.run(1500);

    SimUpdater updater(host, 23, [&bus] { bus.step(); });
    spec.minor = 2;
    spec.security_counter = 2;
    const int sent = updater.send(sim_image(spec, key), spec);
    const int activated = updater.control(FwOperation::kActivate);
    const int booted = loader.boot();
    const bool confirmed = loader.confirm();
    std::printf("SIMULATED update sent=%d activated=%d zone=%d confirmed=%d\n", sent, activated, booted, confirmed ? 1 : 0);
    return sent == 0 && activated == 0 && booted == 1 && confirmed ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string fault = argc > 1 ? argv[1] : "none";
    if (fault == "update") return update();
    const auto length = static_cast<std::uint32_t>(argc > 2 ? std::strtoul(argv[2], nullptr, 10) : 8000UL);
    if ((fault != "none" && fault != "fan_stop" && fault != "duplicate" && fault != "host_lost" && fault != "hw_trip") ||
        length < 8000 || length > 600000) {
        std::fprintf(stderr, "usage: node_simulator [none|fan_stop|duplicate|host_lost|hw_trip|update] [8000..600000 ms]\n");
        return 2;
    }

    SimBus bus;
    SimHost host;
    SimPort fan_port, pa_port, psu_port, other_port;
    FanNode fans(fan_port, 0, "SIMULATED-FAN");
    PaNode pa(pa_port, NodeType::kPa1, 0, "SIMULATED-PA");
    PsuNode psu(psu_port, 0, "SIMULATED-PSU");
    PaNode other(other_port, NodeType::kPa1, 0, "SIMULATED-PA-2");
    simulate(fans);
    simulate(pa);
    simulate(psu);
    simulate(other);
    bus.attach(host, host.port);
    bus.attach(fans, fan_port);
    bus.attach(pa, pa_port);
    bus.attach(psu, psu_port);
    start_at(fans, slot_pins(23), 0);
    start_at(pa, slot_pins(1), 0);
    start_at(psu, slot_pins(17), 0);

    for (std::uint32_t ms = 0; ms < length; ++ms) {
        if (ms == 2000) {
            host.order(1, Order::kSetState, 0, 2);
            host.order(17, Order::kSetState, 0, 2);
        }
        if (ms == 2100) host.order(1, Order::kSetState, 0, 3);
        if (ms >= 5500 && ms % 1000 == 500) host.order(23, Order::kFanSet, 0x3F, 40);
        if (ms == 6000) {
            if (fault == "host_lost") host.beating = false;
            if (fault == "hw_trip") pa.sensors.hardware_trip = true;
            if (fault == "duplicate") {
                bus.attach(other, other_port);
                start_at(other, slot_pins(1), ms);
            }
        }
        spin(fans, fault == "fan_stop" && ms >= 6000 ? 2 : kFans);
        bus.step();
    }

    print("fan_board", fans, host);
    print("pa_module", pa, host);
    print("power_supply", psu, host);
    std::printf("SIMULATED fan_duty=%u bus_errors=%u\n", static_cast<unsigned>(fans.duty(0)), static_cast<unsigned>(bus.errors));
    return 0;
}
