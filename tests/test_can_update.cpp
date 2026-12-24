// SYNWAVE-FIRMWARE - update over the SIMULATED bus, fault log, pages of INFO and the service state.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>
#include <memory>

#include "sim_update.hpp"

using namespace synwave::firmware;

static int failures = 0;
#define CHECK(condition)                                             \
    do {                                                             \
        if (!(condition)) {                                          \
            std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
            ++failures;                                              \
        }                                                            \
    } while (false)

namespace {

constexpr std::uint8_t kFanAddress = 23;
constexpr int kOk = 0;
int code(FwResult result) { return static_cast<int>(result); }
int code(Result result) { return static_cast<int>(result); }

SimImage version(std::uint8_t minor, std::uint16_t counter) {
    SimImage spec;
    spec.minor = minor;
    spec.security_counter = counter;
    spec.program_bytes = 900;
    return spec;
}

// A fan board with its memory, rebuilt at every reset as the chip would be.
struct Board {
    SimPower power;
    SimFlash flash{&power};
    SimRecords state{&power}, log_records, counters;
    SimKey key;
    SimBus bus;
    SimHost host;
    SimPort port;
    std::unique_ptr<BootLoader> loader;
    std::unique_ptr<FwReceiver> receiver;
    std::unique_ptr<FaultLog> log;
    std::unique_ptr<FanNode> node;

    Board() {
        const std::vector<std::uint8_t> factory = sim_image(version(1, 1), key);
        flash.write(0, 0, factory.data(), factory.size());
        host.bias_permitted = false;
        bus.attach(host, host.port);
        reset();
        bus.attach(*node, port);
        run(1500);
    }

    void reset(ResetCause cause = ResetCause::kPowerOn) {
        power.restore();
        loader = std::make_unique<BootLoader>(flash, state, Family::kFan, 2, key.keys());
        loader->boot();
        receiver = std::make_unique<FwReceiver>(*loader);
        log = std::make_unique<FaultLog>(log_records);
        port.queue.clear();
        node = std::make_unique<FanNode>(port, 0, "fan");
        simulate(*node);
        node->set_updater(receiver.get());
        node->set_journal(log.get(), &counters, cause);
        node->info.board_revision = 2;
        node->info.security_counter = loader->state().security_counter;
        if (bus.members.size() > 1) bus.members[1].endpoint = node.get();
        start_at(*node, slot_pins(kFanAddress), bus.now);
    }

    void run(std::uint32_t ms) {
        for (std::uint32_t i = 0; i < ms; ++i) {
            spin(*node);
            bus.step();
        }
    }

    SimUpdater updater() {
        return SimUpdater(host, kFanAddress, [this] { run(1); });
    }

    int minor() {
        ImageHeader header;
        return loader->running() >= 0 && loader->check(loader->running(), header) == ImageCheck::kOk ? header.minor : -1;
    }

    int ask(Order order, std::uint16_t parameter = 0, std::uint32_t value = 0) {
        const std::uint8_t counter = host.order(kFanAddress, order, parameter, value);
        run(5);
        const CanFrame* ack = host.last(Msg::kCommandAck, kFanAddress);
        return ack != nullptr && ack->data[1] == counter ? ack->data[2] : -1;
    }

    int heartbeat_state() { return host.last(Msg::kNodeHeartbeat, kFanAddress)->data[2]; }
};

void a_whole_update() {
    Board board;
    SimUpdater host = board.updater();
    const SimImage next = version(2, 2);
    const std::vector<std::uint8_t> image = sim_image(next, board.key);
    CHECK(host.send(image, next, 500) == kOk);  // three segments
    CHECK(board.heartbeat_state() == static_cast<int>(NodeState::kSafeOff) || board.node->updating());
    board.run(150);
    CHECK(board.heartbeat_state() == static_cast<int>(NodeState::kUpdate));
    CHECK(board.node->duty(0) == 100);
    CHECK(board.ask(Order::kFanSet, 0x3F, 40) == code(Result::kBusy));
    CHECK(host.control(FwOperation::kActivate) == kOk && board.node->reset_wanted());
    board.reset(ResetCause::kOrder);
    board.run(1500);
    CHECK(board.minor() == 2 && board.node->on_trial());
    CHECK(host.control(FwOperation::kBegin, 3, 0, 3, 1000) == code(FwResult::kState));
    CHECK(host.control(FwOperation::kConfirm) == kOk && !board.node->on_trial());
    board.run(61000);
    CHECK(!board.node->reset_wanted());
    board.reset();
    CHECK(board.minor() == 2 && board.loader->state().security_counter == 2);
}

void not_confirmed_goes_back() {
    Board board;
    SimUpdater host = board.updater();
    const SimImage next = version(2, 2);
    CHECK(host.send(sim_image(next, board.key), next) == kOk);
    CHECK(host.control(FwOperation::kActivate) == kOk);
    board.reset(ResetCause::kOrder);
    board.run(59000);
    CHECK(!board.node->reset_wanted() && board.minor() == 2);
    board.run(1100);
    CHECK(board.node->reset_wanted());
    board.reset(ResetCause::kOrder);
    CHECK(board.minor() == 1 && !board.loader->pending());
}

void only_with_the_rf_inhibited() {
    Board board;
    SimUpdater host = board.updater();
    board.host.bias_permitted = true;
    board.run(200);
    CHECK(host.control(FwOperation::kBegin, 3, 0, 2, 1156) == code(FwResult::kRfNotInhibited));
    CHECK(!board.node->updating() && board.flash.zones[1][0] == 0xFF);
    board.host.bias_permitted = false;
    board.run(200);
    CHECK(host.control(FwOperation::kBegin, 3, 0, 2, 1156) == kOk && board.node->updating());
    board.host.bias_permitted = true;
    board.run(200);
    CHECK(!board.node->updating() && board.receiver->state() == FwState::kError);

    board.host.bias_permitted = false;
    board.run(200);
    CHECK(host.control(FwOperation::kBegin, 3, 0, 2, 1156) == kOk);
    board.host.beating = false;
    board.run(500);
    CHECK(!board.node->updating());
    board.host.beating = true;
    board.run(200);
    CHECK(host.control(FwOperation::kBegin, 3, 0, 2, 1156) == kOk);
    board.run(10100);
    CHECK(!board.node->updating());  // no frame for ten seconds
}

void bad_images() {
    Board board;
    SimUpdater host = board.updater();
    SimKey stranger;
    CHECK(host.send(sim_image(version(2, 2), stranger), version(2, 2)) == code(FwResult::kSignature));
    CHECK(host.control(FwOperation::kActivate) == code(FwResult::kState));
    CHECK(host.send(sim_image(version(2, 0), board.key), version(2, 0)) == kOk);  // nothing confirmed yet: counter 0
    CHECK(host.control(FwOperation::kAbort) == kOk);
    CHECK(host.send(sim_image(version(2, 2), board.key), version(3, 2)) == code(FwResult::kOldVersion));  // not what BEGIN said
    SimImage wrong = version(2, 2);
    wrong.family = Family::kPa;
    CHECK(host.send(sim_image(wrong, board.key), wrong) == code(FwResult::kFamily));
    CHECK(host.control(FwOperation::kBegin, 3, 0, 2, 0x7FFFFFFF) == code(FwResult::kSize));
    CHECK(board.minor() == 1);

    const SimImage next = version(2, 5);
    CHECK(host.send(sim_image(next, board.key), next) == kOk);
    CHECK(host.control(FwOperation::kActivate) == kOk);
    board.reset();
    board.run(1500);
    CHECK(host.control(FwOperation::kConfirm) == kOk);
    board.reset();
    board.run(1500);
    SimUpdater after = board.updater();
    CHECK(after.send(sim_image(version(3, 4), board.key), version(3, 4)) == code(FwResult::kOldVersion));
}

// One frame in ten is lost, both ways. A lost answer to a control operation makes the host start again.
void with_losses() {
    Board board;
    std::uint32_t random = 12345;
    board.bus.lose = [&random](const CanFrame& frame) {
        random = random * 1103515245U + 12345U;
        const std::uint16_t base = static_cast<std::uint16_t>(frame.id & ~0x1F);
        return (base == static_cast<std::uint16_t>(Msg::kFwData) || base == static_cast<std::uint16_t>(Msg::kFwStatus)) &&
               (random >> 16) % 10 == 0;
    };
    SimUpdater host = board.updater();
    const SimImage next = version(2, 2);
    const std::vector<std::uint8_t> image = sim_image(next, board.key);
    int result = -1;
    for (int attempt = 0; attempt < 20 && result != kOk; ++attempt) result = host.send(image, next);
    CHECK(result == kOk);
}

// The power goes at different writes of an update: the board always comes back with a good image.
void cut_during_the_update() {
    const SimImage next = version(2, 2);
    for (long cut = 0; cut <= 12; ++cut) {
        Board board;
        SimUpdater host = board.updater();
        board.power.writes_left = cut;
        if (host.send(sim_image(next, board.key), next) == kOk) host.control(FwOperation::kActivate);
        board.reset();
        CHECK(board.minor() == 1 || board.minor() == 2);
    }
}

void log_and_info() {
    Board board;
    board.node->sensors.supply_voltage.raw = 4000;
    board.node->sensors.inlet.valid = false;
    board.run(10);
    CHECK(board.log->saved() == 2);  // the start and the alarm
    CHECK(board.ask(Order::kReadLog, 2) == code(Result::kAccepted));
    std::uint8_t record[35] = {};
    unsigned parts = 0;
    for (const SimHost::Heard& heard : board.host.heard) {
        if (heard.frame.id != can_id(Msg::kLogData, kFanAddress)) continue;
        CHECK(get(heard.frame, 0, 2) == 2);
        for (unsigned i = 0; i < 5; ++i) record[heard.frame.data[2] * 5 + i] = heard.frame.data[3 + i];
        ++parts;
    }
    CHECK(parts == kLogParts);
    CHECK(load_le(record, 4) == 2 && load_le(record + 28, 4) == crc32c(record, 28));
    CHECK(load_le(record + 10, 2) == static_cast<std::uint16_t>(Alarm::kFanSupplyOutOfRange));
    CHECK(load_le(record + 16, 2) == 4000);
    CHECK(load_le(record + 20, 2) == kLogNotMeasured);  // the inlet has no reading
    CHECK(board.ask(Order::kReadLog, 3) == code(Result::kOutOfLimits));

    for (std::uint16_t page = 0; page <= 5; ++page) {
        CHECK(board.ask(Order::kReadInfo, page) == code(Result::kAccepted));
        CHECK(board.host.last(Msg::kInfo, kFanAddress)->data[0] == page);
    }
    CHECK(board.host.last(Msg::kInfo, kFanAddress)->data[1] == 2);  // records saved
    CHECK(board.ask(Order::kReadInfo, 6) == code(Result::kOutOfLimits));
    board.reset(ResetCause::kWatchdog);
    board.run(1500);
    CHECK(board.ask(Order::kReadInfo, 4) == code(Result::kAccepted));
    const CanFrame& life = *board.host.last(Msg::kInfo, kFanAddress);
    CHECK(get(life, 5, 2) == 2 && life.data[7] == static_cast<std::uint8_t>(ResetCause::kWatchdog));
    CHECK(board.log->saved() == 3);

    // The ring keeps the last 64, and a record cut in half is not there.
    SimRecords records;
    FaultLog ring(records);
    for (int i = 0; i < 70; ++i) CHECK(ring.add(LogEntry{}) == static_cast<std::uint32_t>(i + 1));
    CHECK(ring.saved() == 70 && ring.oldest() == 7);
    std::uint8_t out[kLogRecordBytes];
    CHECK(!ring.read(6, out) && ring.read(70, out));
    records.slots[(70 - 1) % kLogRecords][3] ^= 1;
    FaultLog again(records);
    CHECK(again.saved() == 69 && !again.read(70, out));
}

void service_state() {
    SimBus bus;
    SimHost host;
    SimPort port;
    PaNode pa(port, NodeType::kPa1, 0, "pa");
    simulate(pa);
    bus.attach(host, host.port);
    bus.attach(pa, port);
    start_at(pa, slot_pins(1), 0);
    const auto ask = [&](Order order, std::uint16_t parameter = 0, std::uint32_t value = 0) {
        const std::uint8_t counter = host.order(1, order, parameter, value);
        bus.run(5);
        const CanFrame* ack = host.last(Msg::kCommandAck, 1);
        return ack != nullptr && ack->data[1] == counter ? static_cast<int>(ack->data[2]) : -1;
    };
    bus.run(1500);
    host.service = true;
    bus.run(200);
    CHECK(ask(Order::kGateTrim, 0, 10) == code(Result::kWrongState));  // bias still permitted
    host.bias_permitted = false;
    bus.run(200);
    CHECK(ask(Order::kGateTrim, 0, 10) == code(Result::kAccepted));
    CHECK(pa.state() == NodeState::kService && !pa.gates_biased() && pa.gate_trim(0) == 10);
    CHECK(ask(Order::kGateTrim, 0, 51) == code(Result::kOutOfLimits));
    CHECK(ask(Order::kGateTrim, 1, static_cast<std::uint32_t>(-50)) == code(Result::kAccepted) && pa.gate_trim(1) == -50);
    CHECK(ask(Order::kSetState, 0, 2) == code(Result::kWrongState));
    CHECK(ask(Order::kSetState, 0, 1) == code(Result::kAccepted) && pa.state() == NodeState::kSafeOff);
    CHECK(ask(Order::kGateTrim, 0, 0) == code(Result::kAccepted));
    host.service = false;
    bus.run(200);
    CHECK(pa.state() == NodeState::kSafeOff);
    host.service = true;
    bus.run(200);
    CHECK(ask(Order::kGateTrim, 0, 0) == code(Result::kAccepted));
    bus.run(kServiceIdleMs);
    CHECK(pa.state() == NodeState::kSafeOff);

    // A biased module takes no update, and a supply with an output on neither.
    SimPower power;
    SimFlash flash(&power);
    SimRecords state;
    SimKey key;
    BootLoader loader(flash, state, Family::kPa, 1, key.keys());
    FwReceiver receiver(loader);
    pa.set_updater(&receiver);
    host.service = false;
    host.bias_permitted = true;
    bus.run(200);
    CHECK(ask(Order::kSetState, 0, 2) == 0 && ask(Order::kSetState, 0, 3) == 0);
    SimUpdater update(host, 1, [&bus] { bus.step(); });
    CHECK(update.control(FwOperation::kBegin, 1, 0, 0, 1000) == code(FwResult::kRfNotInhibited));
    CHECK(pa.gates_biased() && !pa.updating());
    host.bias_permitted = false;
    bus.run(200);
    CHECK(update.control(FwOperation::kBegin, 1, 0, 0, 1000) == kOk && !pa.gates_biased());
    CHECK(ask(Order::kSetState, 0, 2) == code(Result::kBusy));
}

}  // namespace

int main() {
    a_whole_update();
    not_confirmed_goes_back();
    only_with_the_rf_inhibited();
    bad_images();
    with_losses();
    cut_during_the_update();
    log_and_info();
    service_state();
    std::printf(failures == 0 ? "OK\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
