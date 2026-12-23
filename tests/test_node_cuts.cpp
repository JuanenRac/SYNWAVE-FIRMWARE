// SYNWAVE-FIRMWARE - power cuts, damaged texts and exact limits of the node core, on a simulated node with fixed seeds.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#include "console.hpp"
#include "sim_platform.hpp"
#include "update_vectors.hpp"
#include "updater.hpp"

using namespace synwave::firmware;

#define CHECK(condition)                              \
    do {                                              \
        if (!(condition)) {                           \
            std::printf("FAIL line %d\n", __LINE__); \
            return 1;                                 \
        }                                             \
    } while (false)

namespace {

// Power goes after `keep` bytes of a write: the slot holds the start of the text and the save does not succeed.
struct CutStore : SimStore {
    std::size_t keep = std::string::npos;
    bool write(int slot, const std::string& data) override {
        if (keep == std::string::npos) return SimStore::write(slot, data);
        slots[slot] = data.substr(0, keep);
        return false;
    }
};

struct Actions : ConsoleActions {
    std::string status() override { return "st"; }
    std::string update_github() override { return "gh"; }
    std::string revert() override { return "rv"; }
    void reboot() override {}
};

std::uint32_t next(std::uint32_t& state) {
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

std::string image_bytes() {
    std::string image;
    for (std::size_t i = 0; i < 5000; ++i) image += static_cast<char>((i * 7) % 256);
    return image;
}

const RunningImage kRunning{"synwave-test", "sim", "0.1.0"};

UpdatePolicy direct_on() {
    UpdatePolicy policy;
    policy.direct = true;
    policy.safe_to_update = true;
    return policy;
}

// A power cut at any byte of a save leaves the settings saved before it.
int cut_saves() {
    Settings first;
    CHECK(first.set("node_id", "first"));
    Settings second = first;
    CHECK(second.set("node_id", "second"));
    Settings third = first;
    CHECK(third.set("node_id", "third"));
    const std::size_t length = encode_config(third, 3).size();
    for (std::size_t keep = 0; keep < length; ++keep) {
        CutStore memory;
        ConfigStore store(memory);
        store.load();
        CHECK(store.save(first) && store.save(second));
        memory.keep = keep;
        CHECK(!store.save(third));
        CHECK(store.revision() == 2 && store.settings().node_id == "second");
        ConfigStore again(memory);
        CHECK(again.load() == (keep == 0 ? ConfigSource::kStored : ConfigSource::kRecovered));
        CHECK(again.revision() == 2 && again.settings().node_id == "second");
    }
    return 0;
}

// Any changed byte of a stored copy makes it be ignored.
int damaged_copies() {
    Settings settings;
    const std::string whole = encode_config(settings, 5);
    std::uint32_t state = 2024;
    for (int round = 0; round < 500; ++round) {
        std::string text = whole;
        const std::size_t at = next(state) % text.size();
        text[at] = static_cast<char>(text[at] ^ static_cast<char>(1 + next(state) % 255));
        Settings read;
        std::uint32_t revision = 0;
        CHECK(!decode_config(text, read, revision) && revision == 0);
    }
    return 0;
}

int setting_limits() {
    Settings settings;
    CHECK(settings.set("node_id", std::string(32, 'a')) && !settings.set("node_id", std::string(33, 'b')));
    CHECK(settings.node_id == std::string(32, 'a'));
    CHECK(settings.set("github_owner", std::string(39, 'c')) && !settings.set("github_owner", std::string(40, 'd')));
    CHECK(!settings.set("github_owner", "a_b") && !settings.set("github_owner", ""));
    CHECK(settings.set("ip_netmask", "128.0.0.0") && settings.set("ip_netmask", "255.255.255.254"));
    CHECK(!settings.set("ip_netmask", "255.255.255.255"));
    // Every setting at its longest still fits in one stored copy.
    for (const char* key : {"ip_address", "ip_gateway", "ip_dns"}) CHECK(settings.set(key, "255.255.255.255"));
    Settings read;
    std::uint32_t revision = 0;
    CHECK(decode_config(encode_config(settings, 999999999U), read, revision) && revision == 999999999U);
    CHECK(read.values() == settings.values());
    return 0;
}

int command_limits() {
    SimStore memory;
    ConfigStore store(memory);
    store.load();
    Actions actions;
    const std::string longest = "status" + std::string(kMaxCommandBytes - 6, ' ');
    CHECK(run_command(longest, store, actions) == "st");
    CHECK(run_command(longest + " ", store, actions) == "too long");
    CHECK(run_command("set", store, actions).rfind("unknown command", 0) == 0);
    CHECK(run_command("set  node_id b", store, actions).rfind("not accepted", 0) == 0);
    CHECK(run_command("set node_id a b", store, actions).rfind("not accepted", 0) == 0);
    CHECK(store.revision() == 0 && memory.slots[0].empty() && memory.slots[1].empty());
    return 0;
}

int signature_files() {
    SimSlots slots;
    Updater updater(slots, kRunning, kTestKeyHex);
    const std::string whole = kGood;
    ImageSignature good;
    CHECK(updater.check(whole, good) == UpdateResult::kOk);
    ImageSignature image;
    std::string padded = whole + std::string(kMaxSignatureBytes - whole.size(), ' ');
    CHECK(updater.check(padded, image) == UpdateResult::kOk);
    CHECK(updater.check(padded + " ", image) == UpdateResult::kBadSignatureFile);
    // A cut or changed file is refused, unless everything that was signed is still the same.
    const auto same_or_refused = [&](const std::string& text) {
        ImageSignature read;
        return updater.check(text, read) != UpdateResult::kOk ||
               (signed_message(read) == signed_message(good) && read.signature == good.signature);
    };
    for (std::size_t length = 0; length < whole.size(); ++length) CHECK(same_or_refused(whole.substr(0, length)));
    std::uint32_t state = 77;
    for (int round = 0; round < 200; ++round) {
        std::string text = whole;
        const std::size_t at = next(state) % text.size();
        text[at] = static_cast<char>(text[at] ^ static_cast<char>(1 + next(state) % 255));
        CHECK(same_or_refused(text));
    }
    return 0;
}

// A download that stops anywhere leaves the node on its image.
int cut_downloads() {
    const std::string data = image_bytes();
    for (const std::size_t stop : {std::size_t{0}, std::size_t{1}, std::size_t{1024}, std::size_t{4999}}) {
        for (const int ending : {0, -1}) {
            SimSlots slots;
            Updater updater(slots, kRunning, kTestKeyHex);
            updater.set_policy(direct_on());
            std::size_t at = 0;
            const Reader reader = [&](std::uint8_t* buffer, std::size_t capacity) {
                const std::size_t count = std::min(capacity, stop - at);
                if (count == 0) return ending;
                std::memcpy(buffer, data.data() + at, count);
                at += count;
                return static_cast<int>(count);
            };
            CHECK(updater.apply(UpdateSource::kDirect, kGood, reader) ==
                  (ending < 0 ? UpdateResult::kReadFailed : UpdateResult::kSizeMismatch));
            CHECK(slots.images[1].empty());
            slots.reboot();
            CHECK(slots.running == 0 && !slots.pending);
        }
    }
    return 0;
}

int version_limits() {
    std::uint32_t numbers[4];
    CHECK(parse_version("999999.0.0.999999", numbers) && numbers[0] == 999999U && numbers[3] == 999999U);
    for (const char* bad : {"1000000.0.0", "1.2", "1.2.3.4.5", "1.2.3.", ".1.2.3", "1..2", "v1.2.3", "1.2.3 ", ""}) {
        CHECK(!parse_version(bad, numbers));
    }
    CHECK(is_newer("0.1.0.1", "0.1.0") && !is_newer("0.1.0.0", "0.1.0"));
    return 0;
}

}  // namespace

int main() {
    if (cut_saves() || damaged_copies() || setting_limits() || command_limits()) return 1;
    if (signature_files() || cut_downloads() || version_limits()) return 1;
    std::printf("PASS\n");
    return 0;
}
