// SYNWAVE-FIRMWARE - the requests of the simulated input module, what it keeps and its signed update.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "input_api.hpp"
#include "list_vector.hpp"
#include "sim_platform.hpp"
#include "sim_update.hpp"

using namespace synwave::firmware;

#define CHECK(condition)                              \
    do {                                              \
        if (!(condition)) {                           \
            std::printf("FAIL line %d\n", __LINE__); \
            return 1;                                 \
        }                                             \
    } while (false)

namespace {

struct Counting : InputPlatform {
    void random(std::uint8_t* out, std::size_t length) override {
        for (std::size_t i = 0; i < length; ++i) out[i] = static_cast<std::uint8_t>(++next);
    }
    unsigned next = 0;
};

struct Slot {
    unsigned number;
    const SimKey* key;
};

std::string make_list(std::uint32_t number, const SimKey& signer, const std::vector<Slot>& slots) {
    std::vector<std::uint8_t> list(kListHeaderBytes + slots.size() * kListEntryBytes + kListSignatureBytes, 0);
    std::memcpy(list.data(), "SWPK", 4);
    store_le(list.data() + 4, 2, 1);
    list[6] = static_cast<std::uint8_t>(slots.size());
    store_le(list.data() + 8, 4, number);
    for (std::size_t i = 0; i < slots.size(); ++i) {
        std::uint8_t* entry = list.data() + kListHeaderBytes + i * kListEntryBytes;
        entry[0] = static_cast<std::uint8_t>(slots[i].number);
        std::memcpy(entry + 4, slots[i].key->open, 32);
    }
    const std::size_t body = list.size() - kListSignatureBytes;
    signer.sign(list.data(), body, list.data() + body);
    return std::string(list.begin(), list.end());
}

std::string make_image(std::uint16_t counter, const SimKey& key, unsigned key_number, Family family = Family::kInput) {
    SimImage spec;
    spec.family = family;
    spec.security_counter = counter;
    spec.minor = static_cast<std::uint8_t>(counter);
    std::vector<std::uint8_t> image = sim_image(spec, key);
    store_le(image.data() + 64, 4, key_number);
    key.sign(image.data(), kImageSignedBytes, image.data() + kImageSignedBytes);
    return std::string(image.begin(), image.end());
}

const char* kJson = "application/json";
const char* kBytes = "application/octet-stream";

}  // namespace

int main() {
    // The list of publication keys: root or spare root, a number that only goes up, no key of zeros.
    const SimKey root, spare, first, second, stranger;
    PublicKeys roots = root.keys();
    std::memcpy(roots.key[1], spare.open, 32);
    roots.count = 2;
    PublicationList list;
    const std::string one = make_list(1, root, {{1, &first}});
    const auto read = [&](const std::string& bytes, std::uint32_t lowest) {
        return read_list(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), roots, lowest, list);
    };
    CHECK(read(one, 0) == ListCheck::kOk && list.number == 1 && list.keys.has(1) && !list.keys.has(2));
    CHECK(read(make_list(2, spare, {{2, &second}}), 1) == ListCheck::kOk && !list.keys.has(1) && list.keys.has(2));
    CHECK(read(make_list(2, stranger, {{1, &first}}), 1) == ListCheck::kSignature);
    CHECK(read(one, 2) == ListCheck::kStale);
    CHECK(read(make_list(0, root, {{1, &first}}), 0) == ListCheck::kFormat);
    CHECK(read(make_list(3, root, {{3, &first}}), 0) == ListCheck::kFormat);
    CHECK(read(make_list(3, root, {{1, &first}, {1, &second}}), 0) == ListCheck::kFormat);
    CHECK(read(one.substr(0, one.size() - 1), 0) == ListCheck::kFormat);
    for (std::size_t at = 0; at < one.size(); at += 7) {
        std::string changed = one;
        changed[at] = static_cast<char>(changed[at] ^ 1);
        CHECK(read(changed, 0) != ListCheck::kOk);
    }

    // What the signing tool writes is what the node reads.
    PublicKeys tool_root;
    std::memcpy(tool_root.key[0], kListRootKey, 32);
    tool_root.count = 1;
    CHECK(read_list(kToolList, sizeof(kToolList), tool_root, 0, list) == ListCheck::kOk && list.number == 5 && list.keys.has(1));

    // A module as it leaves the factory.
    SimStore blobs;
    SimRecords records;
    SimFlash flash;
    Counting platform;
    BootLoader loader(flash, records, Family::kInput, 1, PublicKeys());
    const std::string factory = make_image(1, first, 1);
    CHECK(flash.write(0, 0, reinterpret_cast<const std::uint8_t*>(factory.data()), factory.size()));
    InputUnit unit(Montage::Mpx, {"SN1", "2", "0.0.2"}, blobs, platform, &loader, roots);
    unit.start(0);
    CHECK(loader.running() < 0);  // no list, no key to check against
    CHECK(unit.provision_list(one) && unit.list_number() == 1);
    unit.start(0);
    CHECK(loader.running() == 0);

    // Without a pairing only the identity answers.
    std::string bearer;
    std::uint32_t now = 0;
    const auto ask = [&](const char* method, const char* path, const std::string& body = "", const char* type = kJson) {
        return unit.handle({method, path, type, bearer, body}, now);
    };
    CHECK(ask("GET", "/v1/identity").status == 200);
    CHECK(ask("GET", "/v1/identity").body.find("\"type\":\"synwave-input-mpx\"") != std::string::npos);
    CHECK(ask("GET", "/v1/status").status == 401 && ask("PUT", "/v1/stream", "{}").status == 401);
    CHECK(ask("GET", "/v1/none").status == 404 && ask("POST", "/v1/identity").status == 405);
    CHECK(ask("POST", "/v1/pair", "{}").status == 403);  // the button was not pressed
    unit.button(100, now);
    CHECK(ask("POST", "/v1/pair", "{}", "text/plain").status == 415);
    const ApiResponse paired = ask("POST", "/v1/pair", "{}");
    CHECK(paired.status == 200 && paired.body.size() == 74);
    bearer = "Bearer " + paired.body.substr(8, 64);
    CHECK(ask("POST", "/v1/pair", "{}").status == 403);  // once per press
    CHECK(unit.settings().pairing != paired.body.substr(8, 64));  // only the digest is kept
    CHECK(ask("GET", "/v1/status").status == 200);

    // Stream and input: whole changes or none, from factory off.
    CHECK(ask("GET", "/v1/stream").body == "{\"enabled\":false,\"destination\":\"\",\"port\":5004,\"test_tone\":false}");
    for (const char* bad : {"{\"enabled\":true}", "{\"enabled\":true,\"destination\":\"224.0.0.1\"}", "{\"port\":80}", "{\"port\":\"5004\"}",
                            "{\"unknown\":1}", "{\"port\":6000,\"port\":6000}", "{\"port\":6000}x", "{\"destination\":\"a\\n\"}", ""}) {
        CHECK(ask("PUT", "/v1/stream", bad).status == 400);
    }
    CHECK(ask("PUT", "/v1/stream", "{\"enabled\":true,\"destination\":\"10.0.0.2\",\"port\":6000}").status == 200);
    CHECK(unit.node().sending() && unit.node().stream().port == 6000);
    CHECK(ask("PUT", "/v1/input", "{\"gain_db\":21}").status == 400);
    CHECK(ask("PUT", "/v1/input", "{\"gain_db\":-6,\"termination\":false}").body == "{\"gain_db\":-6,\"termination\":false}");

    // The update is off from factory, and waits for the stream to be off.
    CHECK(ask("POST", "/v1/firmware", make_image(2, first, 1), kBytes).status == 403);
    CHECK(ask("PUT", "/v1/firmware", "{\"enabled\":true}").status == 200);
    CHECK(ask("POST", "/v1/firmware", make_image(2, first, 1), kBytes).body.find("stream_on") != std::string::npos);
    CHECK(ask("PUT", "/v1/stream", "{\"enabled\":false}").status == 200);

    // What was saved comes back after a loss of power.
    unit.start(now);
    CHECK(unit.settings().gain_db == -6 && unit.settings().firmware_enabled && unit.node().paired());
    CHECK(ask("GET", "/v1/stream").body.find("\"port\":6000") != std::string::npos);

    const auto refused = [&](const std::string& body, const char* why) {
        const ApiResponse answer = ask("POST", "/v1/firmware", body, kBytes);
        return answer.status >= 400 && answer.body.find(why) != std::string::npos && !unit.reboot_wanted();
    };
    CHECK(refused(make_image(2, stranger, 1), "bad_signature"));
    CHECK(refused(make_image(2, first, 2), "bad_signature"));
    CHECK(refused(make_image(2, first, 1, Family::kFan), "wrong_family"));
    CHECK(refused(make_image(2, first, 1).substr(0, 600), "bad_signature"));
    CHECK(refused(make_image(2, first, 1) + "x", "size_mismatch"));
    CHECK(refused("", "empty"));
    CHECK(refused(make_list(2, stranger, {{1, &stranger}}), "bad_list_signature"));
    CHECK(refused(make_list(1, root, {{1, &second}}), "stale_list"));  // another list under the number in force
    CHECK(refused(make_list(2, root, {{2, &second}}), "list_without_the_running_key"));
    CHECK(unit.list_number() == 1 && loader.keys().has(1) && !loader.keys().has(2));

    // Change of publication key: a list with both, an image signed with the new one, then a list without the old one.
    const std::string both = make_list(2, root, {{1, &first}, {2, &second}});
    CHECK(ask("POST", "/v1/firmware", both + make_image(2, second, 2), kBytes).status == 202);
    CHECK(unit.reboot_wanted() && unit.list_number() == 2);
    now = 1000;
    unit.start(now);
    CHECK(loader.pending() && loader.running() == 1);
    CHECK(ask("POST", "/v1/firmware", make_image(3, second, 2), kBytes).status == 409);
    CHECK(ask("POST", "/v1/firmware/confirm").status == 200 && !loader.pending());
    CHECK(ask("POST", "/v1/firmware/confirm").status == 409);
    CHECK(ask("POST", "/v1/firmware", make_list(3, spare, {{2, &second}}), kBytes).status == 200);
    CHECK(unit.list_number() == 3);
    CHECK(refused(make_image(3, first, 1), "bad_signature"));  // revoked
    CHECK(refused(make_image(1, second, 2), "old_image"));
    CHECK(refused(both, "stale_list"));

    // An image that nobody confirms goes back.
    CHECK(ask("POST", "/v1/firmware", make_image(3, second, 2), kBytes).status == 202);
    unit.start(now);
    CHECK(loader.pending());
    unit.tick(now + kConfirmMs - 1);
    CHECK(!unit.reboot_wanted());
    unit.tick(now + kConfirmMs);
    CHECK(unit.reboot_wanted());
    unit.start(now + kConfirmMs);
    CHECK(!loader.pending() && loader.running() == 1);

    // Held 10 s the button erases the pairing, also after the next start.
    unit.button(kPairEraseHoldMs, now);
    CHECK(ask("GET", "/v1/status").status == 401);
    unit.start(now);
    CHECK(!unit.node().paired());

    // The gain moves over 50 ms and clips without wrapping; the direct component goes away slowly.
    GainRamp ramp;
    ramp.set_db(20);
    bool clipped = false;
    std::vector<std::int32_t> block(1, 1000000);
    ramp.apply(block, clipped);
    CHECK(!clipped && block[0] > 1000000 && block[0] < 2000000);
    for (unsigned ms = 1; ms < kGainFadeMs; ++ms) {
        block[0] = 1000000;
        ramp.apply(block, clipped);
    }
    CHECK(clipped && block[0] == 0x7FFFFF && ramp.now() == gain_of_db(20));
    DcRemover dc(100);
    std::vector<std::int32_t> flat(100, 30);
    dc.apply(flat, clipped);
    CHECK(flat.front() == 30 && flat.back() == 29 && dc.correction() == 1);
    flat.assign(100, 30);
    dc.apply(flat, clipped);
    CHECK(flat.back() == 0 && dc.correction() == 30);

    // What the module would announce.
    const auto txt = input_service_txt(Montage::Aes3, {"SN1", "2", "0.0.2"});
    CHECK(txt.size() == 4 && txt[0] == "type=synwave-input-aes3" && txt[3] == "api=1");
    InputUnit unset(Montage::Invalid, {"SN2", "2", "0.0.2"}, blobs, platform);
    unset.start(0);
    CHECK(unset.handle({"GET", "/v1/identity", "", "", ""}, 0).body.find("\"formats\":[]") != std::string::npos);
    std::printf("PASS input api\n");
    return 0;
}
