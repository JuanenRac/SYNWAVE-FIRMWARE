// SYNWAVE-FIRMWARE - the loader over a SIMULATED flash, with keys made by the test itself.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>

#include "image_vector.hpp"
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

struct Node {
    SimPower power;
    SimFlash flash{&power};
    SimRecords state{&power};
    SimKey key;

    BootLoader loader() { return BootLoader(flash, state, Family::kFan, 2, key.keys()); }
    void put(int zone, const SimImage& spec, const SimKey& with) {
        const std::vector<std::uint8_t> image = sim_image(spec, with);
        flash.erase(zone);
        flash.write(zone, 0, image.data(), image.size());
    }
    int minor(const BootLoader& boot) {
        ImageHeader header;
        return boot.check(boot.running(), header) == ImageCheck::kOk ? header.minor : -1;
    }
};

SimImage version(std::uint8_t minor, std::uint16_t counter) {
    SimImage spec;
    spec.minor = minor;
    spec.security_counter = counter;
    return spec;
}

void the_signer_is_read_by_the_verifier() {
    SimKey key;
    const std::uint8_t message[3] = {1, 2, 3};
    std::uint8_t signature[64];
    key.sign(message, sizeof(message), signature);
    CHECK(ed25519::verify(signature, message, sizeof(message), key.open));
    SimKey other;
    CHECK(!ed25519::verify(signature, message, sizeof(message), other.open));
}

// A header written by tools/sign_firmware.mjs with a throwaway key: both sides agree on the layout.
void the_tool_and_the_loader_agree() {
    SimFlash flash;
    SimRecords state;
    PublicKeys keys;
    for (unsigned i = 0; i < 32; ++i) keys.key[0][i] = image_vector::kKey[i];
    keys.count = 1;
    flash.write(0, 0, image_vector::kImage, sizeof(image_vector::kImage));
    BootLoader loader(flash, state, Family::kFan, 2, keys);
    ImageHeader header;
    CHECK(loader.check(0, header) == ImageCheck::kOk);
    CHECK(header.minor == 2 && header.patch == 3 && header.security_counter == 7);
    CHECK(loader.boot() == 0);
}

void trial_confirm_and_way_back() {
    Node node;
    BootLoader loader = node.loader();
    CHECK(loader.boot() == -1);  // nothing good: only an update
    node.put(0, version(1, 1), node.key);
    CHECK(loader.boot() == 0 && !loader.pending());
    node.put(1, version(2, 2), node.key);
    CHECK(loader.activate());
    CHECK(loader.boot() == 1 && loader.pending() && node.minor(loader) == 2);
    CHECK(loader.boot() == 0 && !loader.pending() && loader.state().security_counter == 0);  // reset before CONFIRM

    CHECK(loader.activate());
    CHECK(loader.boot() == 1);
    CHECK(!loader.activate());  // the other zone is the way back
    CHECK(loader.confirm());
    CHECK(!loader.confirm());
    BootLoader again = node.loader();
    CHECK(again.boot() == 1 && !again.pending() && again.state().security_counter == 2);

    // The old image has a lower counter now: it is neither activated nor a way back.
    CHECK(!again.activate());
    node.flash.zones[1][kImageHeaderBytes] ^= 1;
    CHECK(again.boot() == -1);
}

void what_is_refused() {
    Node node;
    node.put(0, version(1, 3), node.key);
    BootLoader loader = node.loader();
    CHECK(loader.boot() == 0);
    ImageHeader header;
    SimKey stranger;
    node.put(1, version(2, 3), stranger);
    CHECK(loader.check(1, header) == ImageCheck::kSignature && !loader.activate());
    SimImage other = version(2, 3);
    other.family = Family::kPa;
    node.put(1, other, node.key);
    CHECK(loader.check(1, header) == ImageCheck::kFamily);
    other = version(2, 3);
    other.board_min = 3;
    node.put(1, other, node.key);
    CHECK(loader.check(1, header) == ImageCheck::kFamily);
    node.put(1, version(2, 3), node.key);
    node.flash.zones[1][10] ^= 4;  // the counter of the header is signed
    CHECK(loader.check(1, header) == ImageCheck::kSignature);
    node.put(1, version(2, 3), node.key);
    node.flash.zones[1][kImageHeaderBytes + 5] ^= 1;
    CHECK(loader.check(1, header) == ImageCheck::kSignature);
    node.flash.erase(1);
    CHECK(loader.check(1, header) == ImageCheck::kNoImage);
    CHECK(loader.boot() == 0);
}

// The power is cut at every write of an activation, a trial and a confirmation: a good image always boots.
void cuts_at_every_write() {
    for (long cut = 0; cut < 8; ++cut) {
        Node node;
        node.put(0, version(1, 1), node.key);
        BootLoader loader = node.loader();
        CHECK(loader.boot() == 0);
        node.put(1, version(2, 2), node.key);
        node.power.writes_left = cut;
        loader.activate();
        if (loader.boot() >= 0 && loader.pending()) loader.confirm();
        node.power.restore();
        BootLoader after = node.loader();
        CHECK(after.boot() >= 0);
        const int running = node.minor(after);
        CHECK(running == 1 || running == 2);
    }
}

}  // namespace

int main() {
    the_signer_is_read_by_the_verifier();
    the_tool_and_the_loader_agree();
    trial_confirm_and_way_back();
    what_is_refused();
    cuts_at_every_write();
    std::printf(failures == 0 ? "OK\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
