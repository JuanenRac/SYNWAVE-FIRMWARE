// SYNWAVE-FIRMWARE - the fault log of a node: a ring of 64 records of 32 bytes, and the counters of its life.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// A record: 0 number (4), 4 seconds since the start (4), 8 start (2), 10 code (2), 12 severity, 13 state,
// 14 value (2), 16 six measurements (2 each, 0x8000 = not measured), 28 CRC-32C. A record whose CRC does not
// hold (a power cut while it was written) does not exist. The node has no clock: the host dates what it reads.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "crc32c.hpp"

namespace synwave::firmware {

// Non-volatile records, one per slot. The chip gives it; here only the simulator does.
class RecordStore {
public:
    virtual ~RecordStore() = default;
    virtual bool read(unsigned slot, std::uint8_t* out, std::size_t length) const = 0;
    virtual bool write(unsigned slot, const std::uint8_t* data, std::size_t length) = 0;
};

constexpr unsigned kLogRecords = 64;
constexpr std::size_t kLogRecordBytes = 32;
constexpr unsigned kLogMeasures = 6;
constexpr std::uint16_t kLogNotMeasured = 0x8000;
constexpr unsigned kLogParts = 7;  // of 5 bytes each in LOG_DATA

struct LogEntry {
    std::uint16_t code = 0;
    std::uint8_t severity = 0;
    std::uint8_t state = 0;
    std::uint16_t value = 0;
    std::uint32_t seconds = 0;
    std::uint16_t start = 0;
    std::uint16_t measures[kLogMeasures] = {kLogNotMeasured, kLogNotMeasured, kLogNotMeasured,
                                            kLogNotMeasured, kLogNotMeasured, kLogNotMeasured};
};

inline void store_le(std::uint8_t* out, std::size_t bytes, std::uint64_t value) {
    for (std::size_t i = 0; i < bytes; ++i) out[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

inline std::uint64_t load_le(const std::uint8_t* data, std::size_t bytes) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < bytes; ++i) value |= static_cast<std::uint64_t>(data[i]) << (8 * i);
    return value;
}

class FaultLog {
public:
    explicit FaultLog(RecordStore& store) : store_(store) {
        std::uint8_t record[kLogRecordBytes];
        for (unsigned slot = 0; slot < kLogRecords; ++slot) {
            if (!valid(slot, record)) continue;
            const auto number = static_cast<std::uint32_t>(load_le(record, 4));
            if (number > last_) last_ = number;
        }
    }

    // The number given to the record, or 0 when it could not be written.
    std::uint32_t add(const LogEntry& entry) {
        std::uint8_t record[kLogRecordBytes] = {};
        const std::uint32_t number = last_ + 1;
        store_le(record, 4, number);
        store_le(record + 4, 4, entry.seconds);
        store_le(record + 8, 2, entry.start);
        store_le(record + 10, 2, entry.code);
        record[12] = entry.severity;
        record[13] = entry.state;
        store_le(record + 14, 2, entry.value);
        for (unsigned i = 0; i < kLogMeasures; ++i) store_le(record + 16 + 2 * i, 2, entry.measures[i]);
        store_le(record + 28, 4, crc32c(record, 28));
        if (!store_.write((number - 1) % kLogRecords, record, sizeof(record))) return 0;
        last_ = number;
        return number;
    }

    // The 32 bytes of a record still in the ring.
    bool read(std::uint32_t number, std::uint8_t (&out)[kLogRecordBytes]) const {
        if (number == 0 || number > last_) return false;
        return valid((number - 1) % kLogRecords, out) && load_le(out, 4) == number;
    }

    std::uint32_t saved() const { return last_; }  // records written since the factory

    std::uint32_t oldest() const {
        std::uint8_t record[kLogRecordBytes];
        for (std::uint32_t number = last_ > kLogRecords ? last_ - kLogRecords + 1 : 1; number <= last_; ++number) {
            if (read(number, record)) return number;
        }
        return 0;
    }

private:
    bool valid(unsigned slot, std::uint8_t (&record)[kLogRecordBytes]) const {
        return store_.read(slot, record, sizeof(record)) && load_le(record + 28, 4) == crc32c(record, 28);
    }

    RecordStore& store_;
    std::uint32_t last_ = 0;
};

enum class ResetCause : std::uint8_t { kPowerOn = 0, kVoltage = 1, kWatchdog = 2, kOrder = 3 };

// Seconds of running, starts and the cause of the last reset, in two copies.
struct LifeCounters {
    std::uint32_t seconds = 0;
    std::uint16_t starts = 0;
    ResetCause cause = ResetCause::kPowerOn;
    std::uint32_t number = 0;

    void load(const RecordStore& store) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            std::uint8_t data[16];
            if (!store.read(slot, data, sizeof(data)) || load_le(data + 12, 4) != crc32c(data, 12)) continue;
            const auto found = static_cast<std::uint32_t>(load_le(data, 4));
            if (found < number) continue;
            number = found;
            seconds = static_cast<std::uint32_t>(load_le(data + 4, 4));
            starts = static_cast<std::uint16_t>(load_le(data + 8, 2));
            cause = static_cast<ResetCause>(data[10]);
        }
    }

    bool save(RecordStore& store) {
        std::uint8_t data[16] = {};
        store_le(data, 4, ++number);
        store_le(data + 4, 4, seconds);
        store_le(data + 8, 2, starts);
        data[10] = static_cast<std::uint8_t>(cause);
        store_le(data + 12, 4, crc32c(data, 12));
        return store.write(number & 1U, data, sizeof(data));
    }
};

}  // namespace synwave::firmware
