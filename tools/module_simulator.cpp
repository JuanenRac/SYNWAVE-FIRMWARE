// SYNWAVE-FIRMWARE - the simulated module controller: starts with its settings, says who it is and keeps or rolls back an image.
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>. GPL-3.0-or-later.
//
// No pin, bus or RF output exists here. Updates are off, as on a new controller.

#include <cstdio>

#include "identity.hpp"
#include "release_source.hpp"
#include "sim_platform.hpp"
#include "update_key.hpp"

int main() {
    using namespace synwave::firmware;
    SimStore memory;
    ConfigStore config(memory);
    if (config.load() == ConfigSource::kDefaults && !config.save(Settings{})) return 1;
    SimSlots slots;
    Updater updater(slots, {"synwave-firmware", "simulator", SYNWAVE_VERSION}, kUpdatePublicKeyHex);
    updater.set_policy(policy_of(config.settings()));
    if (boot_action(slots.pending_confirmation(), SelfTest::kPassed, 0) == BootAction::kConfirm && !slots.confirm()) return 1;

    const Identity identity{"synwave-firmware", SYNWAVE_VERSION, "simulator", config.settings().node_id};
    Status status;
    status.config_revision = config.revision();
    status.direct_updates = updater.policy().direct;
    status.github_updates = updater.policy().github;
    std::printf("identity %s\nstatus %s\n", identity_json(identity).c_str(), status_json(status).c_str());
    return updater.may_update(UpdateSource::kDirect) == UpdateResult::kDisabled ? 0 : 1;
}
