// =============================================================================
// SYNWAVE - core/protection_state.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#pragma once

#include <cstdint>

namespace synwave::firmware {

enum class State { Unknown, Normal, Fault };

// The protection state of a module. A fault stays until somebody clears it with the cause gone. The physical protection does not depend on this code.
class Protection {
public:
    explicit Protection(std::uint32_t freshness_limit_ms) : limit_ms_(freshness_limit_ms) {}

    State update(bool over_temperature, std::uint32_t age_ms) {
        cause_ = over_temperature;
        fresh_ = age_ms <= limit_ms_;
        latched_ = latched_ || over_temperature;
        return state();
    }

    State state() const {
        if (latched_) {
            return State::Fault;
        }
        return fresh_ ? State::Normal : State::Unknown;
    }

    bool clear() {
        if (cause_ || !fresh_) {
            return false;
        }
        latched_ = false;
        return true;
    }

private:
    std::uint32_t limit_ms_;
    bool cause_ = false;
    bool fresh_ = false;
    bool latched_ = false;
};

}  // namespace synwave::firmware
