// SYNWAVE-FIRMWARE - the frames of the bus against the shared vectors.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include <cstdio>
#include <cstring>
#include <set>
#include <string>

#include "can_protocol.hpp"
#include "can_vectors.hpp"

using namespace synwave::firmware;

static int failures = 0;
#define CHECK(condition)                                               \
    do {                                                               \
        if (!(condition)) {                                            \
            std::printf("FAIL line %d: %s\n", __LINE__, #condition);   \
            ++failures;                                                \
        }                                                              \
    } while (false)

int main() {
    std::set<std::string> seen;
    for (const auto& vector : can_vectors::kFrames) {
        seen.insert(vector.message);
        const MessageSpec* spec = nullptr;
        for (const MessageSpec& item : kMessages) {
            if (std::strcmp(item.name, vector.message) == 0) spec = &item;
        }
        CHECK(spec != nullptr);
        if (spec == nullptr) continue;
        CanFrame frame = make_frame(spec->message, vector.address);
        unsigned count = 0;
        for (const FieldSpec& field : spec->fields) {
            if (field.size == 0) break;
            if (count < vector.count) put(frame, field.offset, field.size, static_cast<std::uint64_t>(vector.values[count]));
            ++count;
        }
        CHECK(count == vector.count);
        CHECK(frame.id == vector.id);
        CHECK(std::memcmp(frame.data, vector.data, 8) == 0);
        Msg message{};
        std::uint8_t address = 0;
        CHECK(parse(frame, message, address));
        CHECK(message == spec->message && address == vector.address);
    }
    CHECK(seen.size() == sizeof(kMessages) / sizeof(kMessages[0]));

    for (const auto& refused : can_vectors::kRefused) {
        CanFrame frame;
        frame.id = refused.id;
        frame.length = refused.length;
        std::memcpy(frame.data, refused.data, 8);
        Msg message{};
        std::uint8_t address = 0;
        CHECK(!parse(frame, message, address));
    }

    // What is not measured travels as zero with its bit clear; what does not fit is held and marked.
    const Reading missing[3] = {{5000, true}, {123, false}, {70000, true}};
    const CanFrame dc = measurement(Msg::kMeasDc, 1, missing, 9);
    CHECK(get(dc, 0, 2) == 5000 && get(dc, 2, 2) == 0 && get(dc, 4, 2) == 65535);
    CHECK(dc.data[6] == 0x0D && dc.data[7] == 9);
    const Reading cold[3] = {{-100, true}, {-40000, true}, {0, false}};
    const CanFrame thermal = measurement(Msg::kMeasThermal, 3, cold, 1);
    CHECK(get(thermal, 0, 2) == 0xFF9C && get(thermal, 2, 2) == 0x8000 && thermal.data[6] == 0x0B);

    std::printf(failures == 0 ? "OK\n" : "FAILED\n");
    return failures == 0 ? 0 : 1;
}
