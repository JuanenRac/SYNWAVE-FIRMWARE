// =============================================================================
// SYNWAVE - tests/test_protection_state.cpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
#include "protection_state.hpp"

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { std::printf("FAIL line %d\n", __LINE__); return 1; } } while (false)

int main() {
    using synwave::firmware::Protection;
    using synwave::firmware::State;
    Protection protection(500);
    CHECK(protection.state() == State::Unknown);
    CHECK(protection.update(false, 100) == State::Normal);
    CHECK(protection.update(false, 501) == State::Unknown);
    CHECK(protection.update(true, 100) == State::Fault);
    CHECK(!protection.clear());
    CHECK(protection.update(false, 100) == State::Fault);
    CHECK(protection.clear());
    CHECK(protection.state() == State::Normal);
    return 0;
}
