// =============================================================================
// SYNWAVE - tests/test_protection_limits.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Deterministic tests of the limits and the failure paths of the protection state.
#include "protection_state.hpp"

#include <cstdint>
#include <cstdio>
#include <limits>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

using synwave::firmware::Protection;
using synwave::firmware::State;

static int freshness_boundary() {
    Protection protection(500);
    CHECK(protection.update(false, 0) == State::Normal);
    CHECK(protection.update(false, 499) == State::Normal);
    CHECK(protection.update(false, 500) == State::Normal);
    CHECK(protection.update(false, 501) == State::Unknown);
    CHECK(protection.update(false, 500) == State::Normal);
    return 0;
}

static int zero_limit() {
    Protection protection(0);
    CHECK(protection.update(false, 0) == State::Normal);
    CHECK(protection.update(false, 1) == State::Unknown);
    return 0;
}

static int extreme_values() {
    const std::uint32_t max = std::numeric_limits<std::uint32_t>::max();
    Protection protection(max);
    CHECK(protection.update(false, max) == State::Normal);
    Protection tight(max - 1);
    CHECK(tight.update(false, max) == State::Unknown);
    CHECK(tight.update(false, max - 1) == State::Normal);
    return 0;
}

static int fresh_start_is_unknown() {
    Protection protection(500);
    CHECK(protection.state() == State::Unknown);
    CHECK(!protection.clear());
    CHECK(protection.state() == State::Unknown);
    return 0;
}

static int fault_wins_over_stale_data() {
    Protection protection(500);
    CHECK(protection.update(true, 100000) == State::Fault);
    CHECK(protection.state() == State::Fault);
    return 0;
}

static int fault_stays_after_the_cause_is_gone() {
    Protection protection(500);
    CHECK(protection.update(true, 10) == State::Fault);
    CHECK(protection.update(false, 10) == State::Fault);
    CHECK(protection.update(false, 600) == State::Fault);
    CHECK(protection.state() == State::Fault);
    return 0;
}

static int clear_needs_fresh_data_and_no_cause() {
    Protection protection(500);
    protection.update(true, 10);
    CHECK(!protection.clear());
    protection.update(false, 600);
    CHECK(!protection.clear());
    CHECK(protection.state() == State::Fault);
    protection.update(false, 10);
    CHECK(protection.clear());
    CHECK(protection.state() == State::Normal);
    return 0;
}

static int clear_is_refused_while_the_cause_is_present_and_fresh() {
    Protection protection(500);
    protection.update(true, 0);
    CHECK(!protection.clear());
    CHECK(!protection.clear());
    CHECK(protection.state() == State::Fault);
    return 0;
}

static int clear_twice_and_without_a_fault() {
    Protection protection(500);
    protection.update(false, 10);
    CHECK(protection.clear());
    CHECK(protection.state() == State::Normal);
    protection.update(true, 10);
    protection.update(false, 10);
    CHECK(protection.clear());
    CHECK(protection.clear());
    CHECK(protection.state() == State::Normal);
    return 0;
}

static int a_new_fault_latches_again_after_a_clear() {
    Protection protection(500);
    protection.update(true, 10);
    protection.update(false, 10);
    CHECK(protection.clear());
    CHECK(protection.update(true, 10) == State::Fault);
    CHECK(protection.update(false, 10) == State::Fault);
    CHECK(protection.clear());
    CHECK(protection.state() == State::Normal);
    return 0;
}

static int staleness_after_a_clear_is_unknown() {
    Protection protection(500);
    protection.update(true, 10);
    protection.update(false, 10);
    CHECK(protection.clear());
    CHECK(protection.update(false, 501) == State::Unknown);
    return 0;
}

int main() {
    if (freshness_boundary() != 0) return 1;
    if (zero_limit() != 0) return 1;
    if (extreme_values() != 0) return 1;
    if (fresh_start_is_unknown() != 0) return 1;
    if (fault_wins_over_stale_data() != 0) return 1;
    if (fault_stays_after_the_cause_is_gone() != 0) return 1;
    if (clear_needs_fresh_data_and_no_cause() != 0) return 1;
    if (clear_is_refused_while_the_cause_is_present_and_fresh() != 0) return 1;
    if (clear_twice_and_without_a_fault() != 0) return 1;
    if (a_new_fault_latches_again_after_a_clear() != 0) return 1;
    if (staleness_after_a_clear_is_unknown() != 0) return 1;
    return 0;
}
