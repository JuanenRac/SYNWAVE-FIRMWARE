// SYNWAVE-FIRMWARE - the simulated input module: packets, signal rules and pairing.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>
#include <string>
#include <vector>

#include "input_node.hpp"

using namespace synwave::firmware;

#define CHECK(condition)                              \
    do {                                              \
        if (!(condition)) {                           \
            std::printf("FAIL line %d\n", __LINE__); \
            return 1;                                 \
        }                                             \
    } while (false)

static InputReading good() {
    InputReading out;
    out.locked = true;
    out.signal = true;
    return out;
}

static StreamSettings to(const char* destination) {
    StreamSettings out;
    out.enabled = true;
    out.destination = destination;
    return out;
}

int main() {
    // Nothing is sent from factory, and only a unicast destination is taken.
    InputNode mpx(Montage::Mpx, 0x11223344, 0xFFFF);
    const std::vector<std::int32_t> block(192, 0x123456);
    CHECK(!mpx.sending());
    CHECK(!mpx.packet(block, good(), 0));
    for (const char* bad : {"", "224.0.0.1", "255.255.255.255", "0.1.2.3", "host", "10.0.0.256"}) {
        CHECK(!mpx.set_stream(to(bad)));
    }
    CHECK(mpx.set_stream(to("10.0.0.2")));
    StreamSettings low = to("10.0.0.2");
    low.port = 80;
    CHECK(!mpx.set_stream(low));
    CHECK(mpx.stream().port == kRtpDefaultPort);

    // The packet: header, extension with the state of the signal and 576 bytes of L24.
    auto packet = mpx.packet(block, good(), 1);
    CHECK(packet && packet->size() == 12 + 12 + 576);
    CHECK((*packet)[0] == 0x90 && (*packet)[2] == 0xFF && (*packet)[3] == 0xFF);
    CHECK((*packet)[12] == 0xBE && (*packet)[13] == 0xDE && (*packet)[16] == 0x13);
    CHECK((*packet)[17] == (kSignalPresent | kSignalLocked));  // not calibrated
    CHECK((*packet)[18] == 1 && (*packet)[19] == 0x24 && (*packet)[20] == 0x68);
    CHECK((*packet)[24] == 0x12 && (*packet)[25] == 0x34 && (*packet)[26] == 0x56);
    mpx.set_calibration({2000, 1500});
    packet = mpx.packet(block, good(), 2);
    CHECK((*packet)[2] == 0 && (*packet)[3] == 0 && (*packet)[7] == 192);
    CHECK(((*packet)[17] & kSignalCalibrated) != 0);
    CHECK(!mpx.packet(std::vector<std::int32_t>(96, 0), good(), 3));  // not a block of this montage

    // AES3: parity, validity or data that is not audio give zeros and say why; good again only after 500 ms.
    InputNode aes(Montage::Aes3, 1, 0);
    CHECK(aes.set_stream(to("192.168.1.10")));
    const std::vector<std::int32_t> audio(96, 1000);
    CHECK((aes.packet(audio, good(), 0)->at(17) & kSignalPresent) != 0);
    InputReading data = good();
    data.pcm = false;
    auto silent = aes.packet(audio, data, 1);
    CHECK(silent->at(17) == (kSignalLocked | kSignalCalibrated | kSignalNotPcm) && silent->at(26) == 0);
    CHECK((aes.packet(audio, good(), 2)->at(17) & kSignalPresent) == 0);
    CHECK((aes.packet(audio, good(), 501)->at(17) & kSignalPresent) == 0);
    CHECK((aes.packet(audio, good(), 502)->at(17) & kSignalPresent) != 0);

    // A board that was never set sends nothing.
    CHECK(montage_of(0) == Montage::Invalid && montage_of(7) == Montage::Invalid && montage_of(2) == Montage::Aes3);
    InputNode none(Montage::Invalid, 1, 0);
    CHECK(!none.set_stream(to("10.0.0.2")) && !none.sending());

    // Pairing: only inside the window a press opens, once; a long press erases it.
    const std::string key(64, 'a');
    CHECK(!aes.pair(key, 0) && !aes.authorised(""));
    aes.button(100, 1000);
    CHECK(!aes.pair("short", 1001));
    CHECK(!aes.pair(key, 1000 + kPairWindowMs));
    aes.button(100, 70000);
    CHECK(aes.pair(key, 70001));
    CHECK(!aes.pair(std::string(64, 'b'), 70002));
    CHECK(aes.authorised(key) && !aes.authorised(std::string(64, 'b')));
    aes.button(kPairEraseHoldMs, 80000);
    CHECK(!aes.paired() && !aes.authorised(key) && !aes.pair(key, 80001));
    std::printf("PASS input node\n");
    return 0;
}
