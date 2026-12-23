// SYNWAVE-FIRMWARE - firmware entry point: the controller basics only. No bus, pin of a module or RF output is touched.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.

#include "synwave_platform.hpp"

extern "C" void app_main(void) { synwave::firmware::esp::start_node("synwave-firmware"); }
